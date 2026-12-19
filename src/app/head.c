/**
 * @file  head.c
 * @brief 单称头分装状态机
 *
 * 状态流转（每 10 ms 推进一次）：
 *   IDLE → FEED_FAST → FEED_MID → FEED_SLOW → READY
 *        → DISCHARGE（开称斗门+集料门）→ SETTLE（关门稳定）→ FEED_FAST ...
 *
 * TODO(称重)：CS5551(SPI2) 驱动接入后，把下面三处 fallback 时长换成
 *   “当前重量 ≥ 目标 − 减速重量”/“≥ 目标”的重量判定，其余流程不变。
 */
#include "cmsis_os.h"
#include "board.h"
#include "buzzer.h"
#include "gate.h"
#include "head.h"
#include "modbus.h"
#include "params.h"
#include "pwm.h"
#include "step.h"

#define HEAD_TICK_MS      10    /* 状态机节拍 */
#define HEAD_REQ_TIMEOUT  10000 /* 到料后等放料请求超时 10 s */

/* 称重未接入前的降级时长 */
#define FALLBACK_FAST_MS  1000
#define FALLBACK_MID_MS   500
#define FALLBACK_SLOW_MS  500

typedef enum
{
    HD_IDLE = 0,
    HD_FEED_FAST,
    HD_FEED_MID,
    HD_FEED_SLOW,
    HD_READY,     /* 到料完成，等放料请求 */
    HD_DISCHARGE, /* 开门放料 */
    HD_SETTLE,    /* 关门后稳定 */
} hd_state_t;

static hd_state_t s_state;
static uint32_t   s_t0;      /* 进入当前状态的时刻 */
static uint8_t    s_run;     /* 自动循环标志 */
static uint8_t    s_alarm;   /* 本头报警（等料超时）*/
static uint8_t    s_manual;  /* 手动放料：放完回 IDLE */

static void head_enter(hd_state_t st)
{
    s_state = st;
    s_t0 = osKernelGetTickCount();
}

static uint32_t head_elapsed(void)
{
    return osKernelGetTickCount() - s_t0;
}

/* 进入加料阶段：开振动并设定振幅 */
static void head_feed(uint16_t duty, hd_state_t st)
{
    pwm_set(PWM_MAIN, duty);
    pwm_set(PWM_SUB,  g_params.pwm_sub);
    pwm_enable(1);
    head_enter(st);
}

/* 关门：两门都回到关闭态 */
static void head_close_doors(void)
{
    gate_set(GATE_BUCKET, 0);
    gate_set(GATE_COLLECT, 0);
}

void head_start(void)
{
    s_alarm = 0;
    s_manual = 0;
    s_run = 1;
    head_feed(g_params.pwm_main, HD_FEED_FAST);
}

void head_stop(void)
{
    s_run = 0;
    s_manual = 0;
    pwm_enable(0);
    head_close_doors();
    head_enter(HD_IDLE);
}

void head_reset(void)
{
    s_alarm = 0;
    buzzer_set(0);
    head_stop();
}

void head_discharge(void)
{
    if (s_run) return;          /* 自动运行中不允许手动放料 */
    s_manual = 1;
    gate_set(GATE_BUCKET, 1);
    gate_set(GATE_COLLECT, 1);
    head_enter(HD_DISCHARGE);
}

uint16_t head_status(void)
{
    uint16_t st = 0;

    if (s_state >= HD_FEED_FAST && s_state <= HD_FEED_SLOW) st |= ST_PWM;
    if (s_state == HD_READY)                                st |= ST_WEIGH_OK;
    if (s_state == HD_DISCHARGE)                            st |= ST_DOOR;
    if (s_alarm)                                            st |= ST_ALARM;
    return st;
}

/* 一次状态推进；返回后状态可能已变化 */
static void head_process(void)
{
    switch (s_state)
    {
    case HD_FEED_FAST:
        /* TODO(称重)：weight >= target - decel 时进入中加 */
        if (head_elapsed() >= FALLBACK_FAST_MS)
            head_feed(g_params.pwm_main_mid, HD_FEED_MID);
        break;

    case HD_FEED_MID:
        /* TODO(称重)：进入慢加阈值可由 decel_weight 细分 */
        if (head_elapsed() >= FALLBACK_MID_MS)
            head_feed(g_params.pwm_main_slow, HD_FEED_SLOW);
        break;

    case HD_FEED_SLOW:
        /* TODO(称重)：weight >= target 时视为到料 */
        if (head_elapsed() >= FALLBACK_SLOW_MS)
        {
            pwm_enable(0);      /* 到料停振 */
            head_enter(HD_READY);
        }
        break;

    case HD_READY:
        /* YX 放料请求：PC13 光耦闭合（低有效，board_opto_get 已取反）*/
        if (board_opto_get() & 0x01)
        {
            gate_set(GATE_BUCKET, 1);
            gate_set(GATE_COLLECT, 1);
            head_enter(HD_DISCHARGE);
        }
        else if (head_elapsed() >= HEAD_REQ_TIMEOUT)
        {
            s_alarm = 1;        /* 等料超时：报警，需 HMI 复位 */
            buzzer_set(1);
            head_stop();
        }
        break;

    case HD_DISCHARGE:
        if (head_elapsed() >= g_params.door_open_ms)
        {
            head_close_doors();
            if (s_manual)
            {
                s_manual = 0;
                head_enter(HD_IDLE);
            }
            else
            {
                head_enter(HD_SETTLE);
            }
        }
        break;

    case HD_SETTLE:
        if (head_elapsed() >= g_params.settle_ms)
        {
            modbus_count_inc(); /* 一包完成 */
            if (s_run) head_feed(g_params.pwm_main, HD_FEED_FAST);
            else       head_enter(HD_IDLE);
        }
        break;

    case HD_IDLE:
    default:
        break;
    }
}

static void head_task(void *argument)
{
    (void)argument;

    for (;;)
    {
        head_process();
        osDelay(HEAD_TICK_MS);
    }
}

static const osThreadAttr_t s_head_task_attr = {
    .name       = "head",
    .stack_size = 768,          /* 内含 step_move 阻塞调用，留足栈 */
    .priority   = (osPriority_t)osPriorityNormal,
};

/* 供 Modbus 命令线圈调用的动作钩子 */
static const mb_actions_t s_actions = {
    .on_start     = head_start,
    .on_stop      = head_stop,
    .on_reset     = head_reset,
    .on_discharge = head_discharge,
};

void head_init(void)
{
    step_init();
    gate_init();
    head_enter(HD_IDLE);

    modbus_register_actions(&s_actions);
    modbus_set_status(head_status);
    osThreadNew(head_task, NULL, &s_head_task_attr);
}
