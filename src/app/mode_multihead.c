/**
 * @file  mode_multihead.c
 * @brief 模式 0：多头定量分装机工艺层（单头状态机 + CAN 多节点协调）
 *
 * 单头流程：
 *   IDLE → 快加 → 中加 → 慢加 →（补重 BZC 时再微调）→ READY
 *        → 收到放料请求/自动放料 → 开门放料（称斗门+集料门）→ 关门稳定
 *        → 包数+1 → 下一循环
 *
 * 说明：本板每次只控制本机这一个称重头，多头的其余头通过 CAN（1~16 节点）
 * 以心跳/在线表/命令报文协调；主机按拨码 SW1 位1 决定。
 */
#include <stddef.h>
#include <string.h>
#include "stm32f1xx_hal.h"
#include "crc16.h"
#include "modbus.h"
#include "mb_map.h"
#include "params.h"
#include "mode.h"
#include "mode_multihead.h"
#include "can_node.h"
#include "board.h"
#include "dip.h"
#include "gate.h"
#include "pwm.h"
#include "opto.h"
#include "buzzer.h"
#include "weigh.h"
#include "wdg.h"

/* ── 多头参数/配方双备份 Flash 布局（page 58/59，各 1KB）─────────
 * 规划：0x0800E800/0x0800EC00 多头；0x0800F000/0x0800F400 螺旋（阶段5）；
 * 0x0800FC00 仍为旧固件参数迁移页，不可占用。 */
#define MH_FLASH_A          0x0800E800U
#define MH_FLASH_B          0x0800EC00U
#define MH_RECORD_MAGIC     0x4648504DU /* "MPHF"（小端） */
#define MH_RECORD_VER       0x0100U

typedef struct
{
    uint32_t magic;
    uint16_t ver;
    uint16_t seq;
    uint16_t len;
    uint16_t params[MB_REG_MH_COUNT];
    uint16_t recipes[(uint16_t)(MB_REG_MH_RECIPE_NUM * MB_REG_MH_RECIPE_LEN)];
    uint16_t crc;
} mh_record_t;

static mh_record_t s_image; /* 静态镜像，避免 1KB 任务栈溢出 */
static int8_t  s_bank = -1;
static uint16_t s_seq;

/* ── 状态机定义 ─────────────────────────────────────────────── */
#define MH_REQ_TIMEOUT      10000U
#define MH_FEED_TIMEOUT     15000U
#define MH_FALLBACK_FAST    1000U
#define MH_FALLBACK_MID     500U
#define MH_FALLBACK_SLOW    500U
#define MH_CLEAR_TIME       5000U
#define MH_BZC_MAX_RETRY    3U
#define MH_DONE_PULSE_MS    100U

typedef enum
{
    MH_ST_IDLE = 0,
    MH_ST_FEED_FAST,
    MH_ST_FEED_MID,
    MH_ST_FEED_SLOW,
    MH_ST_BZC_SETTLE,
    MH_ST_BZC_FEED,
    MH_ST_READY,
    MH_ST_DISCHARGE,
    MH_ST_SETTLE,
    MH_ST_CLEAR,
} mh_state_t;

static mh_state_t s_state;
static uint32_t s_t0;
static uint32_t s_feed_start;
static uint8_t  s_run;
static uint8_t  s_manual;
static uint8_t  s_alarm;
static int16_t  s_weight;
static int16_t  s_base;
static uint8_t  s_bzc_retry;
static uint8_t  s_req_disch;
static uint8_t  s_disch_step;
static uint16_t s_result_weight;
static uint16_t s_last_dev;
static uint8_t  s_group_bags_done;
static uint8_t  s_group_sent;
static uint8_t  s_loop;
static uint8_t  s_gloop;
static uint8_t  s_seq_mode;
static uint8_t  s_link_test;
static uint8_t  s_empty_run;
static uint8_t  s_can_fault;
static uint32_t s_done_due;
static uint32_t s_done_end;
static int16_t  s_last_feed_w;
static uint32_t s_last_feed_change;

static uint16_t mh_p(uint16_t off)
{
    return mode_mh_param_get(off);
}

static int32_t mh_abs32(int32_t v)
{
    return (v < 0) ? -v : v;
}

static uint32_t mh_now(void)
{
    return HAL_GetTick();
}

/* 空包运行/连机测试时屏蔽重量判据，按固定时长走完流程（方便无料联调） */
static uint8_t mh_use_weight(void)
{
    if (!weigh_ready()) return 0U;
    if (s_empty_run || s_link_test) return 0U;
    return 1U;
}

/* 相对本周起称重基准的增量是否达到 goal（未标定/空包测试返回 0，走时长降级） */
static uint8_t mh_reached(int32_t goal)
{
    if (!mh_use_weight()) return 0U;
    return (((int32_t)s_weight - (int32_t)s_base) >= goal) ? 1U : 0U;
}

static uint16_t mh_decel(void)
{
    uint16_t submode = mh_p(MH_SUBMODE);
    uint16_t grain = mh_p(MH_GRAIN_WEIGHT);
    if (submode == 1U && grain > 0U) return grain; /* 数粒模式减速点=单粒重量 */
    return g_params.decel_weight;
}

/* ── Flash 持久化 ───────────────────────────────────────────── */
static uint8_t record_valid(uint32_t addr, uint16_t *seq_out)
{
    const mh_record_t *r = (const mh_record_t *)(uintptr_t)addr;
    if (r->magic != MH_RECORD_MAGIC) return 0U;
    if (r->ver != MH_RECORD_VER) return 0U;
    if (r->len != (uint16_t)sizeof(mh_record_t)) return 0U;
    if (r->crc != crc16_modbus((const uint8_t *)r,
                               (uint16_t)offsetof(mh_record_t, crc))) return 0U;
    if (seq_out) *seq_out = r->seq;
    return 1U;
}

static void record_apply(const mh_record_t *r)
{
    uint16_t total = (uint16_t)(MB_REG_MH_COUNT);
    for (uint16_t i = 0; i < total; i++) mode_mh_param_set(i, r->params[i]);
    uint16_t rec = (uint16_t)(MB_REG_MH_RECIPE_NUM * MB_REG_MH_RECIPE_LEN);
    for (uint16_t i = 0; i < rec; i++) mode_mh_recipe_set(i, r->recipes[i]);
}

static void storage_load(void)
{
    uint16_t seq_a = 0, seq_b = 0;
    uint8_t ok_a = record_valid(MH_FLASH_A, &seq_a);
    uint8_t ok_b = record_valid(MH_FLASH_B, &seq_b);

    if (!ok_a && !ok_b)
    {
        s_bank = -1;
        s_seq = 0;
        return;
    }
    int8_t pick = 0;
    if (ok_a && ok_b) pick = ((int16_t)(seq_b - seq_a) > 0) ? 1 : 0;
    else              pick = ok_b ? 1 : 0;

    const mh_record_t *r = (const mh_record_t *)(uintptr_t)
        ((pick == 0) ? MH_FLASH_A : MH_FLASH_B);
    record_apply(r);
    s_bank = pick;
    s_seq = r->seq;
}

uint8_t mode_multihead_save_flash(void)
{
    uint16_t total = (uint16_t)(MB_REG_MH_COUNT);
    uint16_t rec = (uint16_t)(MB_REG_MH_RECIPE_NUM * MB_REG_MH_RECIPE_LEN);
    uint32_t page_error = 0;
    FLASH_EraseInitTypeDef erase = {0};

    memset(&s_image, 0, sizeof(s_image));
    s_image.magic = MH_RECORD_MAGIC;
    s_image.ver   = MH_RECORD_VER;
    s_image.seq   = (uint16_t)(s_seq + 1U);
    s_image.len   = (uint16_t)sizeof(mh_record_t);
    for (uint16_t i = 0; i < total; i++) s_image.params[i] = mode_mh_param_get(i);
    for (uint16_t i = 0; i < rec; i++)   s_image.recipes[i] = mode_mh_recipe_get(i);
    s_image.crc = crc16_modbus((const uint8_t *)&s_image,
                               (uint16_t)offsetof(mh_record_t, crc));

    uint8_t target = (s_bank == 0) ? 1U : 0U;
    uint32_t addr = (target == 0U) ? MH_FLASH_A : MH_FLASH_B;

    wdg_feed();
    HAL_FLASH_Unlock();
    erase.TypeErase   = FLASH_TYPEERASE_PAGES;
    erase.PageAddress = addr;
    erase.NbPages     = 1;
    if (HAL_FLASHEx_Erase(&erase, &page_error) != HAL_OK)
    {
        HAL_FLASH_Lock();
        return 1U;
    }
    const uint16_t *src = (const uint16_t *)&s_image;
    for (uint32_t i = 0; i < sizeof(mh_record_t) / 2U; i++)
    {
        if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD,
                              addr + i * 2U, src[i]) != HAL_OK)
        {
            HAL_FLASH_Lock();
            return 1U;
        }
    }
    HAL_FLASH_Lock();
    wdg_feed();

    if (!record_valid(addr, NULL)) return 1U;
    s_bank = (int8_t)target;
    s_seq = s_image.seq;
    return 0U;
}

/* ── 输出/状态辅助 ──────────────────────────────────────────── */
void mode_multihead_sync_outputs(void)
{
    uint16_t f = mh_p(MH_VIB_CENTER_FREQ);
    if (f < 500U) f = 500U;
    if (f > 5000U) f = 5000U;
    pwm_set_freq(f);
    pwm_set(PWM_MAIN, g_params.pwm_main);
    pwm_set(PWM_SUB, g_params.pwm_sub);
}

static void mh_close_doors(void)
{
    gate_set(GATE_BUCKET, 0);
    gate_set(GATE_COLLECT, 0);
}

static void mh_stop_local(void)
{
    uint32_t now = mh_now();
    s_run = 0U;
    s_manual = 0U;
    s_req_disch = 0U;
    s_loop = 0U;
    s_gloop = 0U;
    s_seq_mode = 0U;
    s_link_test = 0U;
    s_empty_run = 0U;
    s_bzc_retry = 0U;
    s_group_sent = 0U;
    s_done_due = 0U;
    s_done_end = 0U;
    pwm_enable(0);
    mh_close_doors();
    s_state = MH_ST_IDLE;
    s_t0 = now;
}

static void mh_alarm(void)
{
    mh_stop_local();
    s_alarm = 1U;
    buzzer_set(1);
}

static void mh_start_local(void)
{
    if (weigh_flags() & WF_CAL_BUSY) return;
    if (s_run) return;

    s_alarm = 0U;
    buzzer_set(0);
    s_manual = 0U;
    s_run = 1U;
    s_req_disch = 0U;
    s_bzc_retry = 0U;
    s_group_sent = 0U;
    s_group_bags_done = 0U;
    s_weight = weigh_grams();
    s_base = s_weight;
    s_feed_start = mh_now();
    s_last_feed_w = s_weight;
    s_last_feed_change = s_feed_start;
    mh_close_doors();
    mode_multihead_sync_outputs();
    pwm_set(PWM_SUB, g_params.pwm_sub);
    s_state = MH_ST_FEED_FAST;
    s_t0 = s_feed_start;
}

static void mh_feed_enter(mh_state_t st)
{
    uint32_t now = mh_now();
    uint16_t duty = g_params.pwm_main;
    if (st == MH_ST_FEED_MID)  duty = g_params.pwm_main_mid;
    if (st == MH_ST_FEED_SLOW) duty = g_params.pwm_main_slow;

    if (st == MH_ST_FEED_FAST)
    {
        s_weight = weigh_grams();
        s_base = s_weight;
        s_feed_start = now;
        s_last_feed_w = s_weight;
        s_last_feed_change = now;
        s_bzc_retry = 0U;
        s_group_sent = 0U;
        s_req_disch = 0U;
    }
    pwm_set(PWM_MAIN, duty);
    pwm_set(PWM_SUB, g_params.pwm_sub);
    pwm_enable(1);
    s_state = st;
    s_t0 = now;
}

/* 补料周期振动：按运行/停振时间交替副振占空比 */
static void mh_update_sub(uint32_t now)
{
    if (mh_p(MH_SUB_PERIODIC) == 0U)
    {
        pwm_set(PWM_SUB, g_params.pwm_sub);
        return;
    }
    uint32_t on = mh_p(MH_SUB_VIB_TIME);
    uint32_t off = mh_p(MH_SUB_STOP_DELAY);
    if (on < 10U) on = 10U;
    uint32_t cycle = on + off;
    if (cycle == 0U) cycle = 1U;
    uint32_t phase = (now - s_feed_start) % cycle;
    pwm_set(PWM_SUB, (phase < on) ? g_params.pwm_sub : 0U);
}

/* 数粒模式慢加：按间隔脉冲振动 */
static void mh_sg_gate(uint32_t now)
{
    uint16_t off_ms = mh_p(MH_GRAIN_INTERVAL);
    if (off_ms == 0U) { pwm_enable(1); return; }
    const uint32_t on_ms = 30U;
    uint32_t cycle = on_ms + (uint32_t)off_ms;
    uint32_t phase = (now - s_t0) % cycle;
    pwm_enable((phase < on_ms) ? 1U : 0U);
}

static uint8_t mh_feed_timeout(uint32_t now)
{
    if ((now - s_t0) >= MH_FEED_TIMEOUT) return 1U;
    if (!mh_use_weight()) return 0U;

    uint16_t delta = mh_p(MH_EMPTY_DELTA);
    int32_t diff = mh_abs32((int32_t)s_weight - (int32_t)s_last_feed_w);
    if (delta == 0U || diff >= (int32_t)delta)
    {
        s_last_feed_w = s_weight;
        s_last_feed_change = now;
        return 0U;
    }
    uint16_t empty_ms = mh_p(MH_EMPTY_TIME);
    if (empty_ms > 0U && (now - s_last_feed_change) >= (uint32_t)empty_ms) return 1U;
    return 0U;
}

static void mh_enter_ready(uint32_t now)
{
    pwm_enable(0);
    s_state = MH_ST_READY;
    s_t0 = now;
}

/* 进入放料：manual=1 表示停机手动放料，放完回 IDLE */
static void mh_start_discharge(uint32_t now, uint8_t manual)
{
    s_manual = manual;
    if (!manual) s_req_disch = 0U;
    pwm_enable(0);

    if (mh_use_weight())
    {
        int32_t d = (int32_t)s_weight - (int32_t)s_base;
        if (d < 0) d = 0;
        if (d > 65535) d = 65535;
        s_result_weight = (uint16_t)d;
        int32_t dev = mh_abs32(d - (int32_t)g_params.target_weight);
        s_last_dev = (uint16_t)((dev > 65535) ? 65535 : dev);
    }
    else
    {
        s_result_weight = 0U;
        s_last_dev = 0U;
    }

    mh_close_doors();
    gate_set(GATE_BUCKET, 1);
    gate_set(GATE_COLLECT, 0); /* 预放料开门：先开称斗门 */
    s_disch_step = 0U;
    s_state = MH_ST_DISCHARGE;
    s_t0 = now;
}

static void mh_trigger_discharge(uint32_t now)
{
    if (s_alarm) return;
    if (!s_run && s_state == MH_ST_IDLE)
    {
        mh_start_discharge(now, 1U);
        return;
    }
    if (s_state == MH_ST_READY)
    {
        mh_start_discharge(now, 0U);
        return;
    }
    if (s_state == MH_ST_FEED_FAST || s_state == MH_ST_FEED_MID ||
        s_state == MH_ST_FEED_SLOW || s_state == MH_ST_BZC_SETTLE ||
        s_state == MH_ST_BZC_FEED)
    {
        s_req_disch = 1U; /* 到料完成后立即放料 */
    }
    else if (s_run)
    {
        s_req_disch = 1U;
    }
}

/* ── 状态推进 ───────────────────────────────────────────────── */
static void mh_process_feed(uint32_t now)
{
    if (mh_feed_timeout(now))
    {
        mh_alarm();
        return;
    }
    mh_update_sub(now);

    uint16_t submode = mh_p(MH_SUBMODE);
    int32_t dec = (int32_t)mh_decel();

    if (s_state == MH_ST_FEED_FAST)
    {
        if (mh_reached(dec) || (!mh_use_weight() && (now - s_t0) >= MH_FALLBACK_FAST))
            mh_feed_enter(MH_ST_FEED_MID);
    }
    else if (s_state == MH_ST_FEED_MID)
    {
        if (mh_reached(dec / 2) || (!mh_use_weight() && (now - s_t0) >= MH_FALLBACK_MID))
            mh_feed_enter(MH_ST_FEED_SLOW);
    }
    else /* MH_ST_FEED_SLOW */
    {
        if (submode == 1U) mh_sg_gate(now);
        if (mh_reached((int32_t)g_params.target_weight) ||
            (!mh_use_weight() && (now - s_t0) >= MH_FALLBACK_SLOW))
        {
            pwm_enable(0);
            if (submode == 2U) /* 补重模式：停振后检查是否需微补 */
            {
                s_bzc_retry = 0U;
                s_state = MH_ST_BZC_SETTLE;
                s_t0 = now;
            }
            else
            {
                mh_enter_ready(now);
            }
        }
    }
}

static void mh_process_bzc(uint32_t now)
{
    if (s_state == MH_ST_BZC_SETTLE)
    {
        uint32_t wait = mh_p(MH_SUB_STOP_DELAY);
        if (wait < 50U) wait = 50U;
        if ((now - s_t0) < wait) return;

        if (mh_use_weight() && s_bzc_retry < MH_BZC_MAX_RETRY)
        {
            int32_t target = (int32_t)g_params.target_weight;
            int32_t lower = target - (int32_t)g_params.tol_down;
            if (lower < 0) lower = 0;
            int32_t d = (int32_t)s_weight - (int32_t)s_base;
            if (d < lower)
            {
                s_bzc_retry++;
                pwm_set(PWM_MAIN, g_params.pwm_main_slow);
                pwm_set(PWM_SUB, g_params.pwm_sub);
                pwm_enable(1);
                s_state = MH_ST_BZC_FEED;
                s_t0 = now;
                return;
            }
        }
        mh_enter_ready(now);
        return;
    }

    /* MH_ST_BZC_FEED */
    uint32_t vib = mh_p(MH_SUB_VIB_TIME);
    if (vib < 50U) vib = 50U;
    if (mh_reached((int32_t)g_params.target_weight) || (now - s_t0) >= vib)
    {
        pwm_enable(0);
        s_state = MH_ST_BZC_SETTLE;
        s_t0 = now;
    }
}

static void mh_process_ready(uint32_t now)
{
    uint16_t mode = mh_p(MH_DISCH_MODE);
    uint8_t auto_req = (s_link_test || s_empty_run || s_loop || s_gloop || s_seq_mode) ? 1U : 0U;

    /* 放料方式 0~6 的协调策略（单头本地 + 主机 CAN 广播）：
     * 0 先到先放 / 1 同时放料 / 2 间隔放料 / 3 循环放料 /
     * 4 整组循环 / 5 同时按序 / 6 单称通信（仅外部请求触发） */
    if (auto_req && mode == 6U && !s_link_test && !s_empty_run) auto_req = 0U;

    /* 主机按放料方式广播（每周期一次，到料后重置） */
    if (can_node_is_master() && s_run && !s_group_sent)
    {
        if (s_gloop || mode == 4U)
        {
            can_node_send_cmd(0U, CAN_CMD_DISCH_GROUP, mh_p(MH_GROUP_MASK));
            s_group_sent = 1U;
        }
        else if ((s_loop || s_seq_mode) && (mode == 1U || mode == 5U))
        {
            can_node_send_cmd(0U, CAN_CMD_DISCH_ALL, 0U);
            s_group_sent = 1U;
        }
    }

    uint8_t opto = board_opto_get_debounced();
    uint8_t req = (opto & 0x01U) ? 1U : 0U; /* SN1：包装机下料请求 */
    if (mh_p(MH_PEDAL_EN) != 0U && (opto & 0x02U)) req = 1U; /* SN2：脚踏/外部放料请求 */

    uint8_t auto_ok = (auto_req && mh_p(MH_AUTO_DISCH) != 0U) ? 1U : 0U;
    if (auto_ok && (mode == 2U || mode == 5U))
    {
        /* 间隔/按序放料：按节点号错峰，间隔由 MH_INTERVAL_DELAY 给出 */
        uint32_t delay = (uint32_t)(can_node_local_id() - 1U) * mh_p(MH_INTERVAL_DELAY);
        if ((now - s_t0) < delay) auto_ok = 0U;
    }

    if (s_req_disch || req || auto_ok)
    {
        s_req_disch = 0U;
        mh_start_discharge(now, 0U);
        return;
    }

    if ((now - s_t0) >= MH_REQ_TIMEOUT)
    {
        mh_alarm(); /* 到料后长时间无放料请求/无料 */
    }
}

static void mh_process_discharge(uint32_t now)
{
    uint32_t el = now - s_t0;
    uint32_t pre  = mh_p(MH_PRE_OPEN_TIME);
    uint32_t door = g_params.door_open_ms;
    uint32_t ch   = mh_p(MH_CHANNEL_TIME);
    uint32_t coll = mh_p(MH_COLLECT_TIME);
    uint32_t bclose = mh_p(MH_BUCKET_CLOSE_DELAY);
    if (door < 50U) door = 50U;

    if (s_disch_step == 0U && el >= pre)
    {
        gate_set(GATE_COLLECT, 1);
        s_disch_step = 1U;
    }
    if (s_disch_step == 1U && el >= (pre + door + ch + bclose))
    {
        gate_set(GATE_BUCKET, 0);
        s_disch_step = 2U;
    }
    if (s_disch_step == 2U && el >= (pre + door + ch + bclose + coll))
    {
        gate_set(GATE_COLLECT, 0);
        uint32_t dly = mh_p(MH_SEND_DONE_DELAY);
        uint32_t dur = mh_p(MH_SEND_DONE_TIME);
        if (dur == 0U) dur = MH_DONE_PULSE_MS;
        s_done_due = now + dly;
        s_done_end = s_done_due + dur;
        if (s_manual)
        {
            s_manual = 0U;
            s_state = MH_ST_IDLE;
            s_t0 = now;
        }
        else
        {
            s_state = MH_ST_SETTLE;
            s_t0 = now;
        }
        return;
    }

    /* 兜底：时序参数异常时最长 30s 强制复位，避免门常开 */
    if (el > (pre + door + ch + bclose + coll + 30000U))
    {
        mh_alarm();
    }
}

static void mh_process_settle(uint32_t now)
{
    if ((now - s_t0) < (uint32_t)g_params.settle_ms) return;

    /* 堵料检测：本包确实到料后，放料完残余重量仍大于阈值则报警 */
    uint16_t jam = mh_p(MH_JAM_WEIGHT);
    if (mh_use_weight() && jam > 0U && s_result_weight > jam)
    {
        int32_t residual = (int32_t)s_weight - (int32_t)s_base;
        if (residual > (int32_t)jam)
        {
            mh_alarm();
            return;
        }
    }

    modbus_count_inc();
    s_group_bags_done++;
    if (s_gloop)
    {
        uint16_t bags = mh_p(MH_GROUP_BAGS);
        if (bags > 0U && s_group_bags_done >= bags) s_group_bags_done = 0U;
    }

    if (s_run)
    {
        mh_feed_enter(MH_ST_FEED_FAST);
    }
    else
    {
        s_state = MH_ST_IDLE;
        s_t0 = now;
    }
}

/* ── CAN 命令与节点表 ───────────────────────────────────────── */
static void mh_can_process_cmds(uint32_t now)
{
    can_cmd_t c;
    while (can_node_take_cmd(&c))
    {
        switch (c.cmd)
        {
        case CAN_CMD_START:
            mh_start_local();
            break;
        case CAN_CMD_STOP:
            mh_stop_local();
            break;
        case CAN_CMD_DISCH_HEAD:
            if (c.arg == 0U || c.arg == can_node_local_id())
                mh_trigger_discharge(now);
            break;
        case CAN_CMD_DISCH_ALL:
            mh_trigger_discharge(now);
            break;
        case CAN_CMD_DISCH_GROUP:
            if (c.arg & (uint16_t)(1U << (can_node_local_id() - 1U)))
                mh_trigger_discharge(now);
            break;
        default:
            break;
        }
    }
}

static void mh_update_node_table(const can_node_info_t *local)
{
    for (uint8_t i = 0; i < CAN_NODE_NUM; i++)
    {
        uint8_t id = (uint8_t)(i + 1U);
        const can_node_info_t *n = (id == can_node_local_id()) ? local : can_node_info(id);
        uint8_t online = can_node_is_online(id);
        uint16_t status = (uint16_t)((online ? 0x8000U : 0U) |
                                     (n ? (n->status & 0x7FFFU) : 0U));
        uint16_t base = (uint16_t)(i * 4U);
        mode_node_reg_set((uint16_t)(base + NODE_REG_STATUS), status);
        mode_node_reg_set((uint16_t)(base + NODE_REG_GROUP), n ? n->group : 0U);
        mode_node_reg_set((uint16_t)(base + NODE_REG_TARGET), n ? n->target : 0U);
        mode_node_reg_set((uint16_t)(base + NODE_REG_WEIGHT),
                          n ? (uint16_t)n->weight : 0U);
    }
}

/* ── 对外 API ───────────────────────────────────────────────── */
void mode_multihead_init(void)
{
    memset(&s_image, 0, sizeof(s_image));
    s_bank = -1;
    s_seq = 0;
    s_state = MH_ST_IDLE;
    s_t0 = s_feed_start = 0;
    s_run = s_manual = s_alarm = 0;
    s_weight = s_base = 0;
    s_bzc_retry = s_req_disch = s_disch_step = 0;
    s_result_weight = s_last_dev = 0;
    s_group_bags_done = s_group_sent = 0;
    s_loop = s_gloop = s_seq_mode = s_link_test = s_empty_run = 0;
    s_can_fault = 0;
    s_done_due = s_done_end = 0;
    s_last_feed_w = 0;
    s_last_feed_change = 0;

    storage_load(); /* Flash 有记录则覆盖 mode.c 的默认 RAM 副本 */
    can_node_init();
    can_node_set_period(mh_p(MH_HEARTBEAT_MS));
    can_node_enable((params_device_type() == 0U) ? 1U : 0U);
}

void mode_multihead_tick(void)
{
    if (params_device_type() != 0U) return;

    uint32_t now = mh_now();
    s_weight = weigh_grams();

    can_node_set_period(mh_p(MH_HEARTBEAT_MS));
    can_node_poll();

    if (can_node_take_lost_event())
    {
        /* 主机按离线策略处理：policy=0 保持，policy=1 安全停机并锁存 CAN 故障 */
        if (s_run && can_node_is_master() && mh_p(MH_OFFLINE_POLICY) != 0U)
        {
            s_can_fault = 1U;
            mh_alarm();
        }
    }

    mh_can_process_cmds(now);

    switch (s_state)
    {
    case MH_ST_FEED_FAST:
    case MH_ST_FEED_MID:
    case MH_ST_FEED_SLOW:
        mh_process_feed(now);
        break;
    case MH_ST_BZC_SETTLE:
    case MH_ST_BZC_FEED:
        mh_process_bzc(now);
        break;
    case MH_ST_READY:
        mh_process_ready(now);
        break;
    case MH_ST_DISCHARGE:
        mh_process_discharge(now);
        break;
    case MH_ST_SETTLE:
        mh_process_settle(now);
        break;
    case MH_ST_CLEAR:
        if ((now - s_t0) >= MH_CLEAR_TIME)
        {
            pwm_enable(0);
            s_state = MH_ST_IDLE;
            s_t0 = now;
        }
        break;
    case MH_ST_IDLE:
    default:
        break;
    }

    /* 本地节点心跳数据 + 16 节点寄存器映射 */
    if (!s_alarm)
    {
        uint16_t st = mode_multihead_status();
        can_node_set_local(st, g_params.target_weight, s_weight,
                           (uint8_t)mh_p(MH_GROUP_CUR));
    }
    else
    {
        can_node_set_local(mode_multihead_status(), g_params.target_weight, s_weight,
                           (uint8_t)mh_p(MH_GROUP_CUR));
    }
    mh_update_node_table(can_node_info(can_node_local_id()));
}

void mode_multihead_start(void)
{
    mh_start_local();
    if (can_node_is_master()) can_node_send_cmd(0U, CAN_CMD_START, 0U);
}

void mode_multihead_stop(void)
{
    mh_stop_local();
    if (can_node_is_master()) can_node_send_cmd(0U, CAN_CMD_STOP, 0U);
}

void mode_multihead_reset(void)
{
    s_alarm = 0U;
    s_can_fault = 0U;
    buzzer_set(0);
    mh_stop_local();
    if (params_device_type() == 0U) can_node_enable(1U);
}

void mode_multihead_manual_discharge(void)
{
    if (s_run || s_alarm) return;
    mh_start_discharge(mh_now(), 1U);
}

void mode_multihead_clear_material(void)
{
    if (params_device_type() != 0U) return;
    mh_stop_local();
    s_alarm = 0U;
    buzzer_set(0);

    uint16_t clean = mh_p(MH_CLEAN_SPEED);
    if (clean == 0U) clean = 800U;
    pwm_set(PWM_MAIN, clean);
    pwm_set(PWM_SUB, 0U);
    pwm_enable(1);
    s_state = MH_ST_CLEAR;
    s_t0 = mh_now();
}

void mode_multihead_discharge_single(uint16_t head)
{
    if (head < 1U || head > CAN_NODE_NUM) return;
    if (head == can_node_local_id())
    {
        mh_trigger_discharge(mh_now());
    }
    else if (can_node_is_master() && can_node_enabled())
    {
        can_node_send_cmd((uint8_t)head, CAN_CMD_DISCH_HEAD, head);
    }
}

void mode_multihead_discharge_all(void)
{
    mh_trigger_discharge(mh_now());
    if (can_node_is_master() && can_node_enabled())
        can_node_send_cmd(0U, CAN_CMD_DISCH_ALL, 0U);
}

void mode_multihead_discharge_group(uint16_t mask)
{
    if (mask & (uint16_t)(1U << (can_node_local_id() - 1U)))
        mh_trigger_discharge(mh_now());
    if (can_node_is_master() && can_node_enabled())
        can_node_send_cmd(0U, CAN_CMD_DISCH_GROUP, mask);
}

void mode_multihead_toggle(uint16_t cmd)
{
    switch (cmd)
    {
    case MB_CMD_LOOP_TOGGLE:
        s_loop = !s_loop;
        if (s_loop) { s_gloop = 0U; s_seq_mode = 0U; }
        break;
    case MB_CMD_GLOOP_TOGGLE:
        s_gloop = !s_gloop;
        if (s_gloop) { s_loop = 0U; s_seq_mode = 0U; s_group_bags_done = 0U; }
        break;
    case MB_CMD_SEQ_TOGGLE:
        s_seq_mode = !s_seq_mode;
        if (s_seq_mode) { s_loop = 0U; s_gloop = 0U; }
        break;
    case MB_CMD_LINKTEST_TOGGLE:
        s_link_test = !s_link_test;
        break;
    case MB_CMD_EMPTYRUN_TOGGLE:
        s_empty_run = !s_empty_run;
        break;
    default:
        break;
    }
}

uint16_t mode_multihead_status(void)
{
    uint16_t st = 0U;
    if (s_state == MH_ST_FEED_FAST || s_state == MH_ST_FEED_MID ||
        s_state == MH_ST_FEED_SLOW || s_state == MH_ST_BZC_FEED ||
        s_state == MH_ST_CLEAR)
        st |= ST_PWM;
    if (s_state == MH_ST_READY) st |= ST_WEIGH_OK;
    if (s_state == MH_ST_DISCHARGE) st |= ST_DOOR;
    if (s_run) st |= ST_RUN;
    if (s_alarm) st |= ST_ALARM;
    return st;
}

uint8_t mode_multihead_is_idle(void)
{
    return (s_state == MH_ST_IDLE) ? 1U : 0U;
}

static uint16_t popcount16(uint16_t v)
{
    uint16_t c = 0;
    while (v) { c += (uint16_t)(v & 1U); v >>= 1; }
    return c;
}

uint8_t mode_multihead_read_mh(uint16_t off, uint16_t *val)
{
    if (!val) return 0U;
    uint32_t now = mh_now();
    switch (off)
    {
    case MH_PACK_SIGNAL:
    {
        uint16_t s = 0U;
        if (s_state == MH_ST_READY) s |= 0x01U;     /* 料满 */
        if (s_state == MH_ST_DISCHARGE) s |= 0x02U; /* 下料请求/放料中 */
        if (s_done_end != 0U && now >= s_done_due && now < s_done_end)
            s |= 0x04U;                              /* 放料完成脉冲 */
        *val = s;
        return 1U;
    }
    case MH_DISCH_SUBSTATE: *val = (uint16_t)s_state; return 1U;
    case MH_CAN_ONLINE_MAP: *val = can_node_online_map(); return 1U;
    case MH_NODE_ID:        *val = (uint16_t)can_node_local_id(); return 1U;
    case MH_NODE_ROLE:      *val = (uint16_t)(can_node_is_master() ? 1U : 0U); return 1U;
    case MH_OFFLINE_CNT:    *val = can_node_offline_count(); return 1U;
    case MH_ONLINE_NUM:     *val = popcount16(can_node_online_map()); return 1U;
    case MH_RESULT_WEIGHT:  *val = s_result_weight; return 1U;
    case MH_LAST_DEV:       *val = s_last_dev; return 1U;
    default:
        return 0U;
    }
}

uint8_t mode_multihead_can_online(void)
{
    return can_node_is_online(can_node_local_id());
}

uint8_t mode_multihead_can_fault(void)
{
    return s_can_fault;
}

void mode_multihead_mode_changed(void)
{
    mh_stop_local();
    s_alarm = 0U;
    s_can_fault = 0U;
    buzzer_set(0);
    uint8_t en = (params_device_type() == 0U) ? 1U : 0U;
    can_node_enable(en);
    if (en) mode_multihead_sync_outputs();
}

void mode_multihead_on_defaults(void)
{
    mh_stop_local();
    s_alarm = 0U;
    s_can_fault = 0U;
    buzzer_set(0);
    mode_multihead_sync_outputs();
    can_node_set_period(mh_p(MH_HEARTBEAT_MS));
}
