/**
 * @file  mode_screw.c
 * @brief 模式 1：螺旋旋转计量式包装机工艺层
 *
 * 流程：稳定→零点→定值→夹袋→供料(三段脉冲/称重三段)→搅拌→松袋/卸料→下一包。
 * 定量模式使用 TIM3 硬件步进脉冲（PB0 STEP/PB1 DIR），三段脉冲按 70%/20%/10% 分配；
 * 称重模式按快/中/慢频率连续脉冲直到重量到达目标（含修正偏移）。
 * Flash：螺旋参数 + 20 组配方双备份（bank A=F000 2页，bank B=F800 2页）。
 */
#include "mode_screw.h"
#include "mode.h"
#include "mb_map.h"
#include "params.h"
#include "modbus.h"
#include "weigh.h"
#include "gate.h"
#include "pwm.h"
#include "tim_step.h"
#include "buzzer.h"
#include "wdg.h"
#include "stm32f1xx_hal.h"
#include <stddef.h>
#include <string.h>

#define SCR_MAGIC            0x53435257U /* "SCRW" */
#define SCR_VER              0x0100U
#define SCR_FLASH_A          0x0800F000U /* 2 页 2KB */
#define SCR_FLASH_B          0x0800F800U /* 2 页 2KB，含旧参数页 FC00（参数已迁移后使用） */
#define SCR_FLASH_SIZE       2048U
#define SCR_PAYLOAD_HW       (MB_REG_SC_COUNT + MB_REG_SC_RECIPE_NUM * MB_REG_SC_RECIPE_LEN)
#define SCR_STIR_PWM_HZ      1000U
#define SCR_CLEAR_MS         5000U
#define SCR_FEED_TIMEOUT_MS  30000U
#define SCR_ZERO_TIMEOUT_MS  12000U
#define SCR_STABLE_TIMEOUT_MS 2000U

typedef struct __attribute__((packed))
{
    uint32_t magic;
    uint16_t ver;
    uint16_t seq;
    uint16_t len;
    uint16_t sc[MB_REG_SC_COUNT];
    uint16_t recipes[MB_REG_SC_RECIPE_NUM * MB_REG_SC_RECIPE_LEN];
    uint16_t crc;
} scr_record_t;

_Static_assert(sizeof(scr_record_t) <= SCR_FLASH_SIZE, "screw record exceeds 2 pages");

enum
{
    SC_ST_IDLE = 0,
    SC_ST_STABLE,
    SC_ST_ZERO,
    SC_ST_SETVAL,
    SC_ST_CLAMP,
    SC_ST_FEED,
    SC_ST_STIR,
    SC_ST_UNLOAD,
    SC_ST_CLEAR,
    SC_ST_ALARM
};

extern params_t g_params;
extern uint8_t  g_params_dirty;

static scr_record_t s_rec;
static int8_t  s_bank = -1;
static uint16_t s_seq;
static uint8_t s_state = SC_ST_IDLE;
static uint8_t s_stage;
static uint8_t s_run;
static uint8_t s_alarm;
static uint8_t s_zero_tried;
static uint8_t s_feed_paused;
static uint8_t s_out;      /* 输出镜像 bit0..3 = clamp/release/unload/feed */
static uint16_t s_cur_pps;
static uint8_t s_stir_manual;
static uint32_t s_t0, s_stir_t0, s_cycle_t0;
static uint32_t s_stage_p[3]; /* 快/中/慢三段脉冲数 */
static uint16_t s_last_weight; /* 0.1g */
static int16_t  s_last_err;    /* 0.1g */
static uint16_t s_corr_value;
static uint16_t s_corr_cnt;
static uint8_t  s_bags_since_corr;
static int16_t  s_weight_corr; /* 称重模式修正偏移 0.1g */
static uint32_t s_man_unload_until;

/* ── 参数/辅助读写 ─────────────────────────────────────────── */
static uint16_t sc(uint16_t off) { return mode_sc_param_get(off); }
static void sc_set(uint16_t off, uint16_t v) { mode_sc_param_set(off, v); }
static uint32_t sc32(uint16_t hi, uint16_t lo)
{
    return ((uint32_t)sc(hi) << 16) | sc(lo);
}
static uint32_t scr_now(void) { return HAL_GetTick(); }

static void out_set(screw_out_t o, uint8_t on)
{
    screw_out_set(o, on);
    if (on) s_out |= (uint8_t)(1U << (uint8_t)o);
    else    s_out &= (uint8_t)~(1U << (uint8_t)o);
}

static void out_all_off(void)
{
    tim_step_stop_all();
    pwm_enable(0);
    screw_out_all_off();
    s_out = 0U;
    s_cur_pps = 0U;
}

static void screw_alarm(void)
{
    out_all_off();
    s_run = 0U;
    s_alarm = 1U;
    s_state = SC_ST_ALARM;
    buzzer_set(1);
}

/* ── Flash 双备份 ──────────────────────────────────────────── */
static uint16_t crc16_calc(const uint8_t *p, uint16_t len)
{
    uint16_t c = 0xFFFFU;
    for (uint16_t i = 0U; i < len; i++)
    {
        c ^= p[i];
        for (uint8_t b = 0U; b < 8U; b++)
            c = (c & 1U) ? (uint16_t)((c >> 1) ^ 0xA001U) : (uint16_t)(c >> 1);
    }
    return c;
}

static uint8_t record_valid(uint32_t addr)
{
    const scr_record_t *r = (const scr_record_t *)addr;
    if (r->magic != SCR_MAGIC || r->ver != SCR_VER || r->len != SCR_PAYLOAD_HW) return 0U;
    uint16_t crc = crc16_calc((const uint8_t *)r, (uint16_t)offsetof(scr_record_t, crc));
    return (crc == r->crc) ? 1U : 0U;
}

static void record_apply(const scr_record_t *r)
{
    for (uint16_t i = 0U; i < MB_REG_SC_COUNT; i++) sc_set(i, r->sc[i]);
    for (uint16_t i = 0U; i < MB_REG_SC_RECIPE_NUM * MB_REG_SC_RECIPE_LEN; i++)
        mode_sc_recipe_set(i, r->recipes[i]);
}

static void storage_load(void)
{
    uint8_t va = record_valid(SCR_FLASH_A);
    uint8_t vb = record_valid(SCR_FLASH_B);
    if (!va && !vb) return;

    const scr_record_t *ra = (const scr_record_t *)SCR_FLASH_A;
    const scr_record_t *rb = (const scr_record_t *)SCR_FLASH_B;
    const scr_record_t *pick = rb;
    int8_t bank = 1;
    if (va && (!vb || ra->seq >= rb->seq)) { pick = ra; bank = 0; }
    record_apply(pick);
    s_bank = bank;
    s_seq = pick->seq;
}

uint8_t mode_screw_save_flash(void)
{
    memset(&s_rec, 0, sizeof(s_rec));
    s_rec.magic = SCR_MAGIC;
    s_rec.ver = SCR_VER;
    s_rec.seq = (uint16_t)(s_seq + 1U);
    s_rec.len = SCR_PAYLOAD_HW;
    for (uint16_t i = 0U; i < MB_REG_SC_COUNT; i++) s_rec.sc[i] = sc(i);
    for (uint16_t i = 0U; i < MB_REG_SC_RECIPE_NUM * MB_REG_SC_RECIPE_LEN; i++)
        s_rec.recipes[i] = mode_sc_recipe_get(i);
    s_rec.crc = crc16_calc((const uint8_t *)&s_rec, (uint16_t)offsetof(scr_record_t, crc));

    uint8_t target = (s_bank == 0) ? 1U : 0U;
    uint32_t addr = (target == 0U) ? SCR_FLASH_A : SCR_FLASH_B;

    FLASH_EraseInitTypeDef erase = {0};
    uint32_t page_error = 0U;
    erase.TypeErase   = FLASH_TYPEERASE_PAGES;
    erase.PageAddress = addr;
    erase.NbPages     = 2U;

    wdg_feed();
    HAL_FLASH_Unlock();
    if (HAL_FLASHEx_Erase(&erase, &page_error) != HAL_OK)
    {
        HAL_FLASH_Lock();
        return 1U;
    }
    const uint16_t *src = (const uint16_t *)&s_rec;
    for (uint32_t i = 0U; i < (uint32_t)(sizeof(s_rec) / 2U); i++)
    {
        if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD, addr + i * 2U, src[i]) != HAL_OK)
        {
            HAL_FLASH_Lock();
            return 1U;
        }
    }
    HAL_FLASH_Lock();
    wdg_feed();

    if (!record_valid(addr)) return 1U;
    s_bank = (int8_t)target;
    s_seq = s_rec.seq;
    return 0U;
}

/* ── 搅拌与供料辅助 ───────────────────────────────────────── */
static void stir_apply(uint32_t now, uint8_t auto_active)
{
    uint16_t duty = sc(SC_STIR_DUTY);
    uint8_t on = 0U;

    if (s_stir_manual)
    {
        on = (duty > 0U) ? 1U : 0U;
    }
    else if (auto_active && duty > 0U)
    {
        if (sc(SC_STIR_MODE) == 1U)
        {
            on = 1U;
        }
        else
        {
            uint32_t period = sc32(SC_STIR_PERIOD_HI, SC_STIR_PERIOD_LO);
            uint32_t run = sc32(SC_STIR_RUN_HI, SC_STIR_RUN_LO);
            if (period > 0U && run > 0U)
                on = (((now - s_stir_t0) % period) < run) ? 1U : 0U;
        }
    }

    if (on)
    {
        pwm_set_freq(SCR_STIR_PWM_HZ);
        pwm_set(PWM_MAIN, duty);
        pwm_set(PWM_SUB, duty);
        pwm_enable(1U);
    }
    else
    {
        pwm_enable(0U);
    }
}

static void feed_stop_outputs(void)
{
    tim_step_stop_all();
    out_set(SCREW_OUT_FEED, 0U);
    s_cur_pps = 0U;
}

/* 定量模式按 70/20/10 计算三段脉冲；总脉冲过小时只保留前段 */
static void pulse_split(uint32_t total)
{
    uint32_t fast = total * 70U / 100U;
    uint32_t mid  = total * 20U / 100U;
    uint32_t slow = total - fast - mid;
    if (total >= 3U && slow == 0U) { slow = 1U; fast--; }
    s_stage_p[0] = fast;
    s_stage_p[1] = mid;
    s_stage_p[2] = slow;
}

/* 启动第 idx 段脉冲（idx=0 快 /1 中 /2 慢）；返回新 s_stage(1..3)，0=全部完成 */
static uint8_t pulse_start_stage(uint8_t idx)
{
    static const uint16_t freq_reg[3] = { SC_FAST_FREQ, SC_MID_FREQ, SC_SLOW_FREQ };
    while (idx < 3U)
    {
        if (s_stage_p[idx] > 0U)
        {
            uint16_t pps = sc(freq_reg[idx]);
            if (pps == 0U) pps = 100U;
            tim_step_start(STEP_CH1, 0U, pps, s_stage_p[idx]);
            s_cur_pps = pps;
            s_stage = (uint8_t)(idx + 1U);
            return s_stage;
        }
        idx++;
    }
    return 0U;
}

static void enter_clamp(uint32_t now)
{
    out_set(SCREW_OUT_RELEASE, 0U);
    out_set(SCREW_OUT_UNLOAD, 0U);
    out_set(SCREW_OUT_CLAMP, 1U);
    s_t0 = now;
    s_state = SC_ST_CLAMP;
}

static void enter_feed(uint32_t now)
{
    s_feed_paused = 0U;
    s_stage = 0U; /* 0=加料前延时，1..3=定量三段或 1=称重连续供料 */
    s_t0 = now;
    s_stir_t0 = now;
    s_cur_pps = 0U;
    out_set(SCREW_OUT_FEED, 1U);
    s_state = SC_ST_FEED;
}

static void feed_done(uint32_t now)
{
    feed_stop_outputs();
    int16_t wg = weigh_grams();
    uint16_t w = (wg > 0) ? (uint16_t)wg : 0U;
    s_last_weight = w;
    int32_t err = (int32_t)w - (int32_t)g_params.target_weight;
    if (err > 32767) err = 32767;
    if (err < -32768) err = -32768;
    s_last_err = (int16_t)err;

    uint8_t ok = ((err <= (int32_t)g_params.tol_up) &&
                  (-err <= (int32_t)g_params.tol_down)) ? 1U : 0U;
    weigh_settled_set(ok);

    s_t0 = now;
    s_stir_t0 = now;
    s_state = SC_ST_STIR;
}

/* 供料阶段处理（每 10 ms 调用） */
static void feed_tick(uint32_t now)
{
    stir_apply(now, 1U);

    /* 供料使能=0：暂停步进与供料输出，恢复后从加料前延时重新开始 */
    if (sc(SC_FEED_EN) == 0U)
    {
        if (!s_feed_paused)
        {
            feed_stop_outputs();
            s_feed_paused = 1U;
        }
        return;
    }
    if (s_feed_paused)
    {
        s_feed_paused = 0U;
        s_stage = 0U;
        s_t0 = now;
        out_set(SCREW_OUT_FEED, 1U);
        s_cur_pps = 0U;
    }

    if (s_stage == 0U)
    {
        uint32_t pre = sc32(SC_PRE_FEED_DELAY_HI, SC_PRE_FEED_DELAY_LO);
        if ((now - s_t0) < pre) return;
        s_t0 = now;
        if (sc(SC_WORK_MODE) == 0U)
        {
            uint32_t total = sc32(SC_PULSE_SET_HI, SC_PULSE_SET_LO);
            if (total == 0U) { screw_alarm(); return; }
            pulse_split(total);
            if (!pulse_start_stage(0U)) feed_done(now);
        }
        else
        {
            s_stage = 1U; /* 称重连续供料 */
        }
        return;
    }

    if (sc(SC_WORK_MODE) == 0U)
    {
        /* 定量模式：等待当前段脉冲完成，再启动下一段 */
        if (tim_step_is_done(STEP_CH1))
        {
            if (!pulse_start_stage(s_stage)) feed_done(now);
        }
        else if ((now - s_t0) > 60000U)
        {
            screw_alarm();
        }
        return;
    }

    /* 称重模式：按剩余重量切换快/中/慢频率 */
    int32_t w = (int32_t)weigh_grams();
    int32_t target = (int32_t)g_params.target_weight + (int32_t)s_weight_corr;
    if (target <= 0) target = 1;
    int32_t rem = target - w;
    if (rem <= 0)
    {
        feed_done(now);
        return;
    }
    int32_t decel = (int32_t)g_params.decel_weight;
    if (decel <= 0) decel = (target / 5 > 1) ? (target / 5) : 1;
    int32_t slow_thr = decel / 4;
    if (slow_thr < 2) slow_thr = 2;
    uint16_t pps = sc(SC_FAST_FREQ);
    if (rem <= slow_thr) pps = sc(SC_SLOW_FREQ);
    else if (rem <= decel) pps = sc(SC_MID_FREQ);
    if (pps == 0U) pps = 100U;

    if (pps != s_cur_pps)
    {
        tim_step_start(STEP_CH1, 0U, pps, 0U);
        s_cur_pps = pps;
    }
    if ((now - s_t0) > SCR_FEED_TIMEOUT_MS) screw_alarm();
}

/* ── 修正逻辑 ─────────────────────────────────────────────── */
static void apply_correction(void)
{
    if (sc(SC_CORR_EN) == 0U) return;
    uint16_t target = g_params.target_weight;
    if (target == 0U) return;
    if (s_last_weight == 0U) return; /* 无有效称重反馈（空秤/未标定）不修正 */

    int32_t err = (int32_t)s_last_err; /* 0.1g：正=偏重，负=偏轻 */
    uint16_t interval = sc(SC_INTERVAL_BAGS);
    if (interval == 0U) interval = 1U;
    s_bags_since_corr++;
    if (s_bags_since_corr < interval) return;
    s_bags_since_corr = 0U;

    uint8_t strategy = (uint8_t)sc(SC_CORR_STRATEGY);
    uint16_t abs_err = (uint16_t)((err >= 0) ? err : -err);
    if (abs_err == 0U) return;
    if (err > (int32_t)sc(SC_CORR_UP) || -err > (int32_t)sc(SC_CORR_DOWN)) { /* 继续 */ }
    else return;

    if (sc(SC_WORK_MODE) == 0U)
    {
        uint32_t total = sc32(SC_PULSE_SET_HI, SC_PULSE_SET_LO);
        if (total == 0U) return;
        uint32_t adj;
        if (strategy == 0U)
            adj = (uint32_t)(((uint64_t)total * abs_err) / target); /* 按误差比例 */
        else
            adj = (uint32_t)(((uint64_t)total * strategy) / 100U);   /* 固定 1%~7% */
        if (adj == 0U) adj = 1U;
        uint32_t cap = total / 10U;
        if (cap == 0U) cap = 1U;
        if (adj > cap) adj = cap;

        uint32_t nv = total;
        if (err > 0) nv = (total > adj) ? (total - adj) : 1U;
        else         nv = total + adj;
        sc_set(SC_PULSE_SET_HI, (uint16_t)(nv >> 16));
        sc_set(SC_PULSE_SET_LO, (uint16_t)(nv & 0xFFFFU));
        s_corr_value = (uint16_t)(adj & 0xFFFFU);
    }
    else
    {
        int32_t adj = (strategy == 0U) ? (int32_t)abs_err : (int32_t)abs_err * strategy / 10;
        if (adj == 0) adj = 1;
        int32_t cap = target / 5;
        if (cap < 1) cap = 1;
        if (adj > cap) adj = cap;
        if (err > 0) s_weight_corr -= (int16_t)adj;
        else         s_weight_corr += (int16_t)adj;
        int32_t lim = target / 5;
        if (s_weight_corr > lim) s_weight_corr = (int16_t)lim;
        if (s_weight_corr < -lim) s_weight_corr = (int16_t)(-lim);
        s_corr_value = (uint16_t)adj;
    }
    s_corr_cnt++;
}

static void finish_cycle(uint32_t now)
{
    apply_correction();
    modbus_count_inc();
    out_set(SCREW_OUT_CLAMP, 0U);
    out_set(SCREW_OUT_RELEASE, 0U);
    out_set(SCREW_OUT_UNLOAD, 0U);
    out_set(SCREW_OUT_FEED, 0U);
    tim_step_stop_all();
    pwm_enable(0U);
    s_cur_pps = 0U;

    if (s_run && sc(SC_AUTO_FEED_EN) != 0U)
    {
        s_zero_tried = 0U;
        s_t0 = now;
        s_cycle_t0 = now; /* 下一包重新计时 */
        s_state = SC_ST_STABLE;
    }
    else
    {
        s_run = 0U;
        s_state = SC_ST_IDLE;
    }
}

static void enter_unload(uint32_t now)
{
    out_set(SCREW_OUT_CLAMP, 0U);
    s_t0 = now;
    if (sc(SC_RELEASE_EN) != 0U)
    {
        out_set(SCREW_OUT_RELEASE, 1U);
        s_stage = 0U;
    }
    else
    {
        out_set(SCREW_OUT_UNLOAD, 1U);
        s_stage = 1U;
    }
    s_state = SC_ST_UNLOAD;
}

static void stop_internal(void)
{
    out_all_off();
    s_run = 0U;
    s_feed_paused = 0U;
    s_cur_pps = 0U;
    s_stir_manual = 0U;
    s_man_unload_until = 0U;
    s_state = SC_ST_IDLE;
    s_t0 = scr_now();
}

/* ── 状态机节拍 ───────────────────────────────────────────── */
void mode_screw_tick(void)
{
    uint32_t now = scr_now();

    switch (s_state)
    {
    case SC_ST_IDLE:
        if ((s_out & (1U << SCREW_OUT_UNLOAD)) && s_man_unload_until &&
            (int32_t)(now - s_man_unload_until) >= 0)
        {
            out_set(SCREW_OUT_UNLOAD, 0U);
            s_man_unload_until = 0U;
        }
        stir_apply(now, 0U);
        break;

    case SC_ST_STABLE:
        stir_apply(now, 0U);
        if ((weigh_flags() & WF_STABLE) || (now - s_t0) >= SCR_STABLE_TIMEOUT_MS)
        {
            s_zero_tried = 0U;
            s_t0 = now;
            s_state = SC_ST_ZERO;
        }
        break;

    case SC_ST_ZERO:
    {
        uint16_t zi = sc(SC_ZERO_INTERVAL);
        if (zi > 0U && (modbus_count32_get() % zi) == 0U)
        {
            if (!s_zero_tried)
            {
                s_zero_tried = 1U;
                if (!(weigh_flags() & WF_CAL_BUSY)) weigh_tare();
                s_t0 = now;
            }
            /* 等待去皮结束（至少 200ms 且不在校准中），超时兜底继续 */
            if ((now - s_t0) < SCR_ZERO_TIMEOUT_MS)
            {
                if ((now - s_t0) < 200U || (weigh_flags() & WF_CAL_BUSY)) break;
            }
        }
        s_t0 = now;
        s_state = SC_ST_SETVAL;
        break;
    }

    case SC_ST_SETVAL:
        stir_apply(now, 0U);
        if ((now - s_t0) >= sc32(SC_BEFORE_SET_DELAY_HI, SC_BEFORE_SET_DELAY_LO))
            enter_clamp(now);
        break;

    case SC_ST_CLAMP:
        stir_apply(now, 0U);
        if ((now - s_t0) >= sc32(SC_CLAMP_DELAY_HI, SC_CLAMP_DELAY_LO))
            enter_feed(now);
        break;

    case SC_ST_FEED:
        feed_tick(now);
        break;

    case SC_ST_STIR:
    {
        stir_apply(now, 1U);
        uint16_t duty = sc(SC_STIR_DUTY);
        uint32_t dur = (duty > 0U && !s_stir_manual) ? sc32(SC_STIR_RUN_HI, SC_STIR_RUN_LO) : 20U;
        if (dur < 20U) dur = 20U;
        if ((now - s_t0) >= dur)
        {
            stir_apply(now, 0U);
            enter_unload(now);
        }
        break;
    }

    case SC_ST_UNLOAD:
        stir_apply(now, 0U);
        if (s_stage == 0U)
        {
            if ((now - s_t0) >= sc32(SC_RELEASE_DELAY_HI, SC_RELEASE_DELAY_LO))
            {
                out_set(SCREW_OUT_RELEASE, 0U);
                out_set(SCREW_OUT_UNLOAD, 1U);
                s_t0 = now;
                s_stage = 1U;
            }
        }
        else if (s_stage == 1U)
        {
            if ((now - s_t0) >= sc32(SC_ALLOW_UNLOAD_HI, SC_ALLOW_UNLOAD_LO))
            {
                out_set(SCREW_OUT_UNLOAD, 0U);
                s_t0 = now;
                s_stage = 2U;
            }
        }
        else
        {
            if ((now - s_t0) >= sc32(SC_BOTTLE_OFF_DELAY_HI, SC_BOTTLE_OFF_DELAY_LO))
                finish_cycle(now);
        }
        break;

    case SC_ST_CLEAR:
        if ((now - s_t0) >= SCR_CLEAR_MS)
        {
            out_set(SCREW_OUT_FEED, 0U);
            tim_step_stop_all();
            s_run = 0U;
            s_state = SC_ST_IDLE;
        }
        break;

    case SC_ST_ALARM:
    default:
        break;
    }
}

/* ── 对外 API ─────────────────────────────────────────────── */
void mode_screw_init(void)
{
    s_state = SC_ST_IDLE;
    s_run = s_alarm = 0U;
    s_out = 0U;
    s_stir_manual = 0U;
    s_last_weight = 0U;
    s_last_err = 0;
    s_corr_value = 0U;
    s_corr_cnt = 0U;
    s_bags_since_corr = 0U;
    s_weight_corr = 0;
    s_bank = -1;
    s_seq = 0U;
    s_man_unload_until = 0U;
    storage_load();
}

void mode_screw_mode_changed(void)
{
    stop_internal();
    s_alarm = 0U;
    s_stir_manual = 0U;
    buzzer_set(0);
}

void mode_screw_on_defaults(void)
{
    stop_internal();
    s_alarm = 0U;
    s_stir_manual = 0U;
    s_weight_corr = 0;
    s_last_err = 0;
    s_last_weight = 0U;
    s_corr_value = 0U;
    s_corr_cnt = 0U;
    buzzer_set(0);
}

uint8_t mode_screw_start(void)
{
    if (s_alarm) return MB_RES_COND;
    if (s_state != SC_ST_IDLE || s_run) return MB_RES_BUSY;

    if (sc(SC_WORK_MODE) == 0U)
    {
        if (sc32(SC_PULSE_SET_HI, SC_PULSE_SET_LO) == 0U) return MB_RES_RANGE;
    }
    else
    {
        if (g_params.target_weight == 0U) return MB_RES_RANGE;
    }

    out_set(SCREW_OUT_RELEASE, 0U);
    out_set(SCREW_OUT_UNLOAD, 0U);
    out_set(SCREW_OUT_FEED, 0U);
    s_man_unload_until = 0U;
    s_alarm = 0U;
    s_run = 1U;
    s_zero_tried = 0U;
    s_bags_since_corr = 0U;
    s_t0 = scr_now();
    s_stir_t0 = s_t0;
    s_cycle_t0 = s_t0;
    weigh_settled_set(0U);
    s_state = SC_ST_STABLE;
    return MB_RES_OK;
}

void mode_screw_stop(void)
{
    stop_internal();
}

void mode_screw_force_stop(void)
{
    stop_internal();
}

void mode_screw_reset(void)
{
    stop_internal();
    s_alarm = 0U;
    s_stir_manual = 0U;
    buzzer_set(0);
}

void mode_screw_clear_material(void)
{
    stop_internal();
    s_alarm = 0U;
    s_stir_manual = 0U;
    buzzer_set(0);

    uint16_t pps = sc(SC_SLOW_FREQ);
    if (pps == 0U) pps = 500U;
    tim_step_start(STEP_CH1, 0U, pps, 0U);
    out_set(SCREW_OUT_FEED, 1U);
    s_run = 1U;
    s_t0 = scr_now();
    s_state = SC_ST_CLEAR;
}

void mode_screw_feed_toggle(void)
{
    sc_set(SC_FEED_EN, sc(SC_FEED_EN) ? 0U : 1U);
}

void mode_screw_stir_toggle(void)
{
    s_stir_manual = s_stir_manual ? 0U : 1U;
}

void mode_screw_manual_clamp(void)
{
    if (s_state != SC_ST_IDLE || s_run) return;
    uint8_t on = (s_out & (1U << SCREW_OUT_CLAMP)) ? 0U : 1U;
    out_set(SCREW_OUT_RELEASE, 0U);
    out_set(SCREW_OUT_CLAMP, on);
}

void mode_screw_manual_release(void)
{
    if (s_state != SC_ST_IDLE || s_run) return;
    uint8_t on = (s_out & (1U << SCREW_OUT_RELEASE)) ? 0U : 1U;
    out_set(SCREW_OUT_CLAMP, 0U);
    out_set(SCREW_OUT_RELEASE, on);
}

void mode_screw_manual_unload(void)
{
    if (s_state != SC_ST_IDLE || s_run) return;
    uint8_t on = (s_out & (1U << SCREW_OUT_UNLOAD)) ? 0U : 1U;
    out_set(SCREW_OUT_UNLOAD, on);
    if (on)
    {
        uint32_t dur = sc32(SC_ALLOW_UNLOAD_HI, SC_ALLOW_UNLOAD_LO);
        if (dur < 100U) dur = 100U;
        s_man_unload_until = scr_now() + dur;
    }
    else
    {
        s_man_unload_until = 0U;
    }
}

void mode_screw_autofeed_toggle(void)
{
    sc_set(SC_AUTO_FEED_EN, sc(SC_AUTO_FEED_EN) ? 0U : 1U);
}

uint8_t mode_screw_set_confirm(void)
{
    if (s_run || s_state != SC_ST_IDLE) return MB_RES_BUSY;
    uint8_t fail = params_save();
    fail |= mode_screw_save_flash();
    return fail ? MB_RES_FLASH_FAIL : MB_RES_OK;
}

void mode_screw_param_written(uint16_t off, uint16_t val)
{
    /* 参数写入时若正在暂停供料，联动恢复由 tick 按 SC_FEED_EN 读取处理 */
    (void)off;
    (void)val;
}

uint16_t mode_screw_status(void)
{
    uint16_t st = 0U;
    if (s_run) st |= ST_RUN;
    if ((s_out & ((1U << SCREW_OUT_CLAMP) | (1U << SCREW_OUT_RELEASE) |
                  (1U << SCREW_OUT_UNLOAD))) ||
        s_state == SC_ST_CLAMP || s_state == SC_ST_UNLOAD)
        st |= ST_DOOR;
    if (s_state == SC_ST_STIR &&
        (int32_t)s_last_err <= (int32_t)g_params.tol_up &&
        -(int32_t)s_last_err <= (int32_t)g_params.tol_down)
        st |= ST_WEIGH_OK;
    if (s_alarm) st |= ST_ALARM;
    return st;
}

uint8_t mode_screw_is_idle(void)
{
    return (s_state == SC_ST_IDLE && !s_run && s_out == 0U && !s_alarm) ? 1U : 0U;
}

static uint16_t main_state_code(void)
{
    switch (s_state)
    {
    case SC_ST_STABLE:  return 1U; /* 稳定 */
    case SC_ST_ZERO:    return 2U; /* 零点 */
    case SC_ST_SETVAL:  return 3U; /* 定值 */
    case SC_ST_CLAMP:   return 4U; /* 夹袋 */
    case SC_ST_FEED:    return 5U; /* 供料 */
    case SC_ST_STIR:    return 6U; /* 搅拌 */
    case SC_ST_UNLOAD:  return 7U; /* 卸料 */
    default:            return 0U; /* 停止 */
    }
}

/* 定量模式剩余脉冲：当前段剩余 + 后续段 */
static uint32_t pulse_remaining(void)
{
    if (sc(SC_WORK_MODE) != 0U || s_state != SC_ST_FEED || s_stage == 0U) return 0U;
    uint8_t idx = (uint8_t)(s_stage - 1U);
    uint32_t rem = s_stage_p[idx];
    uint32_t done = tim_step_pulse_count(STEP_CH1);
    rem = (done < rem) ? (rem - done) : 0U;
    for (uint8_t i = (uint8_t)(idx + 1U); i < 3U; i++) rem += s_stage_p[i];
    return rem;
}

uint8_t mode_screw_read_sc(uint16_t off, uint16_t *val)
{
    if (!val) return 0U;
    if (params_device_type() != 1U) return 0U; /* 其他模式读静态副本 */
    uint32_t now = scr_now();
    switch (off)
    {
    case SC_MAIN_STATE: *val = main_state_code(); return 1U;
    case SC_TIME_HI:
    {
        uint32_t t = (s_state == SC_ST_IDLE || s_state == SC_ST_ALARM) ? 0U : (now - s_cycle_t0);
        *val = (uint16_t)(t >> 16);
        return 1U;
    }
    case SC_TIME_LO:
    {
        uint32_t t = (s_state == SC_ST_IDLE || s_state == SC_ST_ALARM) ? 0U : (now - s_cycle_t0);
        *val = (uint16_t)(t & 0xFFFFU);
        return 1U;
    }
    case SC_FEED_STAGE: *val = (s_state == SC_ST_FEED) ? s_stage : 0U; return 1U;
    case SC_CUR_FREQ:   *val = s_cur_pps; return 1U;
    case SC_PULSE_HI:
    {
        uint32_t r = pulse_remaining();
        *val = (uint16_t)(r >> 16);
        return 1U;
    }
    case SC_PULSE_LO:
    {
        uint32_t r = pulse_remaining();
        *val = (uint16_t)(r & 0xFFFFU);
        return 1U;
    }
    case SC_OUT_MIRROR:
    {
        uint16_t v = (uint16_t)(s_out & 0x0FU);
        if (s_run) v |= (1U << 4);
        if (pwm_is_on()) v |= (1U << 5);
        if (tim_step_any_active()) v |= (1U << 6);
        if (s_alarm) v |= (1U << 7);
        *val = v;
        return 1U;
    }
    case SC_LAST_WEIGHT: *val = s_last_weight; return 1U;
    case SC_LAST_ERR:    *val = (uint16_t)s_last_err; return 1U;
    case SC_CORR_VALUE:  *val = s_corr_value; return 1U;
    case SC_CORR_CNT:    *val = s_corr_cnt; return 1U;
    case SC_LOCK_FLAGS:
    {
        uint16_t v = 0U;
        if (s_run) v |= 1U;
        if (s_state == SC_ST_CLAMP || (s_out & (1U << SCREW_OUT_CLAMP))) v |= 2U;
        if (s_state == SC_ST_FEED) v |= 4U;
        if (pwm_is_on()) v |= 8U;
        if (s_alarm) v |= 16U;
        if (tim_step_any_active()) v |= 32U;
        *val = v;
        return 1U;
    }
    default:
        return 0U;
    }
}
