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
#include "adc_fb.h"
#include "board.h"
#include "buzzer.h"
#include "dip.h"
#include "gate.h"
#include "head.h"
#include "modbus.h"
#include "opto.h"
#include "params.h"
#include "pwm.h"
#include "step.h"
#include "wdg.h"
#include "weigh.h"

#define HEAD_TICK_MS      10    /* 状态机节拍 */
#define HEAD_REQ_TIMEOUT  10000 /* 到料后等放料请求超时 10 s */
#define HEAD_FEED_TIMEOUT 15000 /* 加料阶段无进展超时（无料报警）*/

/* 称重未标定时的降级时长 */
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
static uint8_t    s_alarm;   /* 本头报警 */
static uint8_t    s_manual;  /* 手动放料：放完回 IDLE */
static int16_t    s_weight;  /* 当前重量 0.1 g */
static int16_t    s_base;    /* 本周期起始重量（增量称重基准），抵消周期内零漂/蠕变 */

/* 重量增量是否达到 goal（相对本周期起始基准；未标定时恒不成立，走时长降级）*/
static uint8_t head_reached(int16_t goal)
{
    int32_t delta = (int32_t)s_weight - (int32_t)s_base;
    return (weigh_ready() && delta >= goal) ? 1 : 0;
}

/* 目标减量阈值，负数按 0 处理 */
static int16_t head_threshold(uint16_t minus)
{
    int16_t th = (int16_t)g_params.target_weight - (int16_t)minus;
    return (th < 0) ? 0 : th;
}

static void head_enter(hd_state_t st)
{
    s_state = st;
    s_t0 = osKernelGetTickCount();
}

static uint32_t head_elapsed(void)
{
    return osKernelGetTickCount() - s_t0;
}

/* 进入加料阶段：开振动并设定振幅；每周期快加起点锁存基准重量 */
static void head_feed(uint16_t duty, hd_state_t st)
{
    if (st == HD_FEED_FAST) s_base = s_weight;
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
    if (weigh_flags() & WF_CAL_BUSY) return; /* 校准进行中禁止启动加料 */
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
        /* 剩 target - decel 时转中加；未标定时按时长降级 */
        if (head_reached(head_threshold(g_params.decel_weight)) ||
            (!weigh_ready() && head_elapsed() >= FALLBACK_FAST_MS))
            head_feed(g_params.pwm_main_mid, HD_FEED_MID);
        else if (head_elapsed() >= HEAD_FEED_TIMEOUT)
            goto feed_alarm;
        break;

    case HD_FEED_MID:
        if (head_reached(head_threshold((uint16_t)(g_params.decel_weight / 2))) ||
            (!weigh_ready() && head_elapsed() >= FALLBACK_MID_MS))
            head_feed(g_params.pwm_main_slow, HD_FEED_SLOW);
        else if (head_elapsed() >= HEAD_FEED_TIMEOUT)
            goto feed_alarm;
        break;

    case HD_FEED_SLOW:
        /* 到达目标重量即停振到料 */
        if (head_reached((int16_t)g_params.target_weight) ||
            (!weigh_ready() && head_elapsed() >= FALLBACK_SLOW_MS))
        {
            pwm_enable(0);
            head_enter(HD_READY);
        }
        else if (head_elapsed() >= HEAD_FEED_TIMEOUT)
            goto feed_alarm;
        break;

    case HD_READY:
        /* YX 放料请求：PC13 光耦闭合（低有效，使用消抖后的电平） */
        if (board_opto_get_debounced() & 0x01)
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
    return;

feed_alarm:
    s_alarm = 1;        /* 加料超时：多数是料盘无料 */
    buzzer_set(1);
    head_stop();
}

static void head_task(void *argument)
{
    (void)argument;

    for (;;)
    {
        /* 采样一次重量并同步给 Modbus（寄存器 4x17，按 16 位有符号解析）*/
        (void)weigh_read_raw();
        if (weigh_apply_done())
        {
            /* 去皮/标定的多点平均已执行完成：把新校准值立即落盘 */
            weigh_cal_t cal;
            weigh_get_cal(&cal);
            params_cal_update(&cal);
        }
        s_weight = weigh_grams();
        modbus_weight_set((uint16_t)weigh_grams_stable()); /* HMI 显示用慢滤波值 */
        modbus_dbg_set(weigh_dbg_word(0), weigh_dbg_word(1));

        /* 拨码与光耦消抖：都按 10ms 节拍采样，连续多次一致才认账 */
        dip_poll();
        opto_poll();

        /* 反馈电压：门与振动的实际驱动状态，供断线/堵转判断 */
        adc_fb_poll();
        modbus_adc_set(adc_fb_mv(ADC_FB_GATE_MAIN), adc_fb_mv(ADC_FB_GATE_SUB),
                       adc_fb_mv(ADC_FB_VIB_SUB), adc_fb_mv(ADC_FB_VIB_MAIN));

        wdg_feed();     /* 看门狗未启用时为空操作 */

        head_process();
        /* 仅空载待机时允许自动跟踪零点，加料/放料过程中关闭 */
        weigh_zero_track_set((s_state == HD_IDLE) ? 1 : 0);
        osDelay(HEAD_TICK_MS);
    }
}

/* 去皮：请求多点平均后更新零点；完成事件在 head_task 中统一落盘 */
static void head_tare(void)
{
    /* 运行中或已有校准请求进行时拒绝，防止误触把运行中的秤清零 */
    if (s_run || (weigh_flags() & WF_CAL_BUSY)) return;
    weigh_tare();
}

/* 标定：秤上放 ref_g01（0.1g）砝码后调用；完成事件在 head_task 中统一落盘 */
static void head_calibrate(uint16_t ref_g01)
{
    if (ref_g01 == 0) return;
    if (s_run || (weigh_flags() & WF_CAL_BUSY)) return;
    weigh_calibrate(ref_g01);
}

static const osThreadAttr_t s_head_task_attr = {
    .name       = "head",
    .stack_size = 1024,         /* 含 step_move 与校准保存调用链，留足栈 */
    .priority   = (osPriority_t)osPriorityNormal,
};

/* 供 Modbus 命令线圈调用的动作钩子 */
static const mb_actions_t s_actions = {
    .on_start     = head_start,
    .on_stop      = head_stop,
    .on_reset     = head_reset,
    .on_discharge = head_discharge,
    .on_tare      = head_tare,
    .on_calibrate = head_calibrate,
};

void head_init(void)
{
    step_init();
    gate_init();
    pwm_start();                  /* 初始化 TIM4 通道但保持输出关闭，等加料时使能 */
    weigh_init(params_cal_get()); /* 加载已保存的零点/比例 */
    /* 取零值延时与重量补偿跟随参数（称重初始化后显式同步一次） */
    weigh_zero_settle_set(g_params.settle_ms);
    weigh_set_compensation((int16_t)g_params.weight_comp);
    head_enter(HD_IDLE);

    modbus_register_actions(&s_actions);
    modbus_set_status(head_status);
    osThreadNew(head_task, NULL, &s_head_task_attr);
}
