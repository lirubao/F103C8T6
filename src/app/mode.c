/**
 * @file  mode.c
 * @brief 双工艺公共层：扩展寄存器映射、命令握手、通信故障安全
 *
 * 寄存器分区见 mb_map.h；多头参数与 8 组配方已由 mode_multihead.c 接入 Flash
 * 双备份（0x0800E800/0x0800EC00），螺旋参数与 20 组配方仍为 RAM 运行副本
 * （阶段 5 接入 Flash）。设备类型、串口编码、通信策略/超时由 params 持久化。
 */
#include <string.h>
#include "stm32f1xx_hal.h"
#include "modbus.h"
#include "mb_map.h"
#include "params.h"
#include "mode.h"
#include "mode_multihead.h"
#include "mode_screw.h"
#include "head.h"
#include "safety.h"
#include "weigh.h"
#include "pwm.h"
#include "dip.h"
#include "buzzer.h"

#define MODE_MAX_MH       MB_REG_MH_COUNT
#define MODE_MAX_SC       MB_REG_SC_COUNT
#define MODE_MAX_NODES    MB_REG_NODE_COUNT
#define MODE_MAX_RECIPE   (MB_REG_SC_RECIPE_NUM * MB_REG_SC_RECIPE_LEN)
#define MODE_MH_RECIPE    (MB_REG_MH_RECIPE_NUM * MB_REG_MH_RECIPE_LEN)
#define RECIPE_MARKER     0xA55AU
#define RECIPE_VER        0x0100U
#define FW_VER_MAIN       0x0103U /* 双工艺扩展版本（阶段5螺旋工艺） */
#define FW_VER_BUILD      0x0003U
#define PROTO_VER         0x0200U

/* 运行副本：多头参数 / 螺旋参数 / CAN 节点 / 配方库 */
static uint16_t s_mh[MODE_MAX_MH];
static uint16_t s_sc[MODE_MAX_SC];
static uint16_t s_nodes[MODE_MAX_NODES];
static uint16_t s_sc_recipe[MODE_MAX_RECIPE];
static uint16_t s_mh_recipe[MODE_MH_RECIPE];

/* 命令握手与目标参数 */
static uint16_t s_last_cmd;
static uint16_t s_last_result = MB_RES_OK;
static uint16_t s_cmd_seq;
static uint16_t s_boot_count;
static uint16_t s_target_type;
static uint16_t s_target_recipe;
static uint16_t s_target_head = 1U;
static uint16_t s_target_group;
static uint8_t  s_estop;      /* 急停锁存 */
static uint8_t  s_link_fault; /* 通信超时安全停机锁存 */
static uint16_t s_addr_cfg;   /* 0=跟随拨码，1~247=强制站号 */

#if defined(USE_FULL_ASSERT)
#endif

static uint8_t running(void)
{
    return (head_status() & (ST_RUN | ST_PWM | ST_DOOR)) ? 1U : 0U;
}

static uint8_t cal_busy(void)
{
    return (weigh_flags() & WF_CAL_BUSY) ? 1U : 0U;
}

/* 范围校验：返回 0 合法 / 0x03 越界 */
static uint8_t chk(uint16_t v, uint16_t lo, uint16_t hi)
{
    return (v < lo || v > hi) ? 0x03U : 0U;
}

/* ── 参数默认值 ─────────────────────────────────────────────── */
static void mode_defaults(void)
{
    memset(s_mh, 0, sizeof(s_mh));
    memset(s_sc, 0, sizeof(s_sc));
    memset(s_nodes, 0, sizeof(s_nodes));
    memset(s_sc_recipe, 0, sizeof(s_sc_recipe));
    memset(s_mh_recipe, 0, sizeof(s_mh_recipe));

    /* 多头默认值（说明书典型值） */
    s_mh[MH_GRAIN_WEIGHT]     = 10;   /* 1.0g/粒 */
    s_mh[MH_GRAIN_INTERVAL]   = 100;
    s_mh[MH_COUNT_TIME]       = 500;
    s_mh[MH_VIB_CENTER_FREQ]  = 1000;
    s_mh[MH_CLEAN_SPEED]      = 800;
    s_mh[MH_MIN_VIB_SPEED]    = 200;
    s_mh[MH_SUB_CENTER_FREQ]  = 1000;
    s_mh[MH_SUB_STOP_DELAY]   = 200;
    s_mh[MH_SUB_VIB_TIME]     = 200;
    s_mh[MH_GROUP_MASK]       = 0x0001;
    s_mh[MH_GROUP_TABLE_BASE] = 0x0001; /* 组0默认包含1号头，其余组为空 */
    s_mh[MH_GROUP_BAGS]       = 1;
    s_mh[MH_JAM_WEIGHT]       = 5;
    s_mh[MH_JAM_TIME]         = 1000;
    s_mh[MH_EMPTY_TIME]       = 5000;
    s_mh[MH_EMPTY_DELTA]      = 2;
    s_mh[MH_SEND_DONE_DELAY]  = 50;
    s_mh[MH_SEND_DONE_TIME]   = 100;
    s_mh[MH_INTERVAL_DELAY]   = 200;
    s_mh[MH_BUCKET_CLOSE_DELAY] = 50;
    s_mh[MH_CHANNEL_TIME]     = 100;
    s_mh[MH_COLLECT_TIME]     = 200;
    s_mh[MH_PRE_OPEN_TIME]    = 100;
    s_mh[MH_PRE_CLOSE_TIME]   = 100;
    s_mh[MH_DOOR_FORCE]       = 500;
    s_mh[MH_AUTO_DISCH]       = 1;
    s_mh[MH_HEARTBEAT_MS]     = 500;
    s_mh[MH_OFFLINE_POLICY]   = 1;

    /* 螺旋默认值 */
    s_sc[SC_WORK_MODE]         = 0;     /* 定量 */
    s_sc[SC_FAST_FREQ]         = 5000;
    s_sc[SC_MID_FREQ]          = 4000;
    s_sc[SC_SLOW_FREQ]         = 2000;
    s_sc[SC_PULSE_SET_HI]      = 0;
    s_sc[SC_PULSE_SET_LO]      = 1000;
    s_sc[SC_PRE_FEED_DELAY_HI] = 0;
    s_sc[SC_PRE_FEED_DELAY_LO] = 500;
    s_sc[SC_CORR_UP]           = 50;
    s_sc[SC_CORR_DOWN]         = 50;
    s_sc[SC_CLAMP_DELAY_HI]    = 0;
    s_sc[SC_CLAMP_DELAY_LO]    = 200;
    s_sc[SC_RELEASE_DELAY_HI]  = 0;
    s_sc[SC_RELEASE_DELAY_LO]  = 200;
    s_sc[SC_RELEASE_EN]        = 1;
    s_sc[SC_BOTTLE_OFF_DELAY_HI] = 0;
    s_sc[SC_BOTTLE_OFF_DELAY_LO] = 100;
    s_sc[SC_ALLOW_UNLOAD_HI]   = 0;
    s_sc[SC_ALLOW_UNLOAD_LO]   = 1000;
    s_sc[SC_STIR_PERIOD_HI]    = 0;
    s_sc[SC_STIR_PERIOD_LO]    = 5000;
    s_sc[SC_STIR_RUN_HI]       = 0;
    s_sc[SC_STIR_RUN_LO]       = 2000;
    s_sc[SC_STIR_DUTY]         = 500;
    s_sc[SC_PULSE_PER_REV]     = 200;
    s_sc[SC_FEED_EN]           = 1;
}

static void recipe_defaults(void)
{
    /* 配方库预留为 0（标识 0≠0xA55A 视为空配方） */
    memset(s_sc_recipe, 0, sizeof(s_sc_recipe));
    memset(s_mh_recipe, 0, sizeof(s_mh_recipe));
}

/* ── 范围校验（写前） ───────────────────────────────────────── */
static uint8_t mh_param_check(uint16_t off, uint16_t v)
{
    /* 8 组称头成员表：16 位任意掩码 */
    if (off >= MH_GROUP_TABLE_BASE && off < (MH_GROUP_TABLE_BASE + MH_GROUP_TABLE_NUM))
        return 0U;
    switch (off)
    {
    case MH_SUBMODE:        return chk(v, 0, 2);
    case MH_GRAIN_WEIGHT:   return chk(v, 0, 5000);
    case MH_GRAIN_INTERVAL: return chk(v, 0, 60000);
    case MH_COUNT_TIME:     return chk(v, 0, 60000);
    case MH_VIB_CENTER_FREQ:
    case MH_SUB_CENTER_FREQ: return chk(v, 500, 5000);
    case MH_CLEAN_SPEED:    return chk(v, 0, 1000);
    case MH_DECEL_FREQ_ADJ: return chk(v, 0, 2000);
    case MH_MIN_VIB_SPEED:  return chk(v, 0, 5000);
    case MH_SUB_PERIODIC:   return chk(v, 0, 1);
    case MH_SUB_STOP_DELAY:
    case MH_SUB_VIB_TIME:   return chk(v, 0, 60000);
    case MH_DISCH_MODE:     return chk(v, 0, 6);
    case MH_GROUP_CUR:      return chk(v, 0, 7);
    case MH_GROUP_MASK:     return chk(v, 0, 0xFFFF);
    case MH_GROUP_BAGS:     return chk(v, 0, 9999);
    case MH_JAM_WEIGHT:     return chk(v, 0, 5000);
    case MH_JAM_TIME:
    case MH_EMPTY_TIME:
    case MH_SEND_DONE_DELAY:
    case MH_SEND_DONE_TIME:
    case MH_INTERVAL_DELAY:
    case MH_BUCKET_CLOSE_DELAY:
    case MH_CHANNEL_TIME:
    case MH_COLLECT_TIME:
    case MH_PRE_OPEN_TIME:
    case MH_PRE_CLOSE_TIME: return chk(v, 0, 60000);
    case MH_EMPTY_DELTA:    return chk(v, 0, 5000);
    case MH_DOOR_FORCE:     return chk(v, 0, 1000);
    case MH_POWERON_DOOR:
    case MH_STOP_ALLOW_DISCH:
    case MH_AUTO_DISCH:
    case MH_PEDAL_EN:
    case MH_LINK_TEST:
    case MH_EMPTY_RUN:      return chk(v, 0, 1);
    case MH_REQ_MODE:
    case MH_SEND_SIGNAL_MODE: return chk(v, 0, 7);
    case MH_HEARTBEAT_MS:   return chk(v, 50, 5000);
    case MH_OFFLINE_POLICY: return chk(v, 0, 1);
    default: return 0x02U; /* 只读/保留偏移 */
    }
}

static uint8_t sc_param_check(uint16_t off, uint16_t v)
{
    switch (off)
    {
    case SC_WORK_MODE: return chk(v, 0, 1);
    case SC_FAST_FREQ:
    case SC_MID_FREQ:
    case SC_SLOW_FREQ: return chk(v, 1, 10000);
    case SC_PULSE_SET_HI: return chk(v, 0, 152);       /* 10,000,000 脉冲上限高字 */
    case SC_PULSE_SET_LO: return 0;
    case SC_PRE_FEED_DELAY_HI:
    case SC_CLAMP_DELAY_HI:
    case SC_RELEASE_DELAY_HI:
    case SC_BOTTLE_OFF_DELAY_HI:
    case SC_ALLOW_UNLOAD_HI:
    case SC_BEFORE_SET_DELAY_HI:
    case SC_STIR_PERIOD_HI:
    case SC_STIR_RUN_HI: return chk(v, 0, 1);          /* ≤99999ms */
    case SC_PRE_FEED_DELAY_LO:
    case SC_CLAMP_DELAY_LO:
    case SC_RELEASE_DELAY_LO:
    case SC_BOTTLE_OFF_DELAY_LO:
    case SC_ALLOW_UNLOAD_LO:
    case SC_BEFORE_SET_DELAY_LO:
    case SC_STIR_PERIOD_LO:
    case SC_STIR_RUN_LO: return 0;
    case SC_INTERVAL_BAGS:
    case SC_ZERO_INTERVAL: return chk(v, 0, 9999);
    case SC_CORR_EN:
    case SC_RELEASE_EN:
    case SC_STIR_MODE:
    case SC_AUTO_FEED_EN:
    case SC_FEED_EN: return chk(v, 0, 1);
    case SC_CORR_UP:
    case SC_CORR_DOWN: return chk(v, 0, 10000);
    case SC_CORR_STRATEGY: return chk(v, 0, 7);
    case SC_STIR_DUTY: return chk(v, 0, 1000);
    case SC_PULSE_PER_REV: return chk(v, 1, 60000);
    default: return 0x02U;
    }
}

/* 配方字段校验：is_sc=1 螺旋配方，按块内偏移检查关键字段 */
static uint8_t recipe_check(uint8_t is_sc, uint16_t off, uint16_t v)
{
    if (off == 0 || off == 1) return 0; /* 标识/版本由指令流程校验 */
    if (is_sc)
    {
        switch (off)
        {
        case 2:  return chk(v, 0, 60000);   /* 目标值 0.1g */
        case 3:  return chk(v, 0, 1);       /* 工作模式 */
        case 4: case 5: case 6: return chk(v, 1, 10000); /* 快中慢频率 */
        case 7:  return chk(v, 0, 152);     /* 脉冲数高字 */
        case 9:  return chk(v, 0, 1);       /* 前延时高字 */
        case 11: return chk(v, 0, 9999);
        case 12: return chk(v, 0, 1);
        case 13: case 14: return chk(v, 0, 10000);
        case 15: return chk(v, 0, 7);
        case 16: case 18: case 21: case 23: case 26: case 29: case 31:
            return chk(v, 0, 1);
        case 20: case 28: case 38: return chk(v, 0, 1);
        case 25: return chk(v, 0, 9999);
        case 33: return chk(v, 0, 1000);
        case 34: case 35: return chk(v, 0, 500);
        case 36: return chk(v, 0, 60000);
        case 37: return chk(v, 1, 60000);
        default: return 0;
        }
    }
    switch (off)
    {
    case 2: case 3: case 4: case 5: return chk(v, 0, 60000); /* 重量 0.1g */
    case 6: case 7: case 8: case 9: return chk(v, 0, 1000);  /* 振幅 ‰ */
    case 10: return chk(v, 0, 2);
    case 11: return chk(v, 0, 5000);
    case 12: case 13: case 15: case 16: return chk(v, 0, 60000);
    case 14: case 18: return chk(v, 500, 5000);
    case 17: return chk(v, 0, 5000);
    case 19: return chk(v, 0, 1);
    case 20: case 21: return chk(v, 0, 60000);
    case 22: return chk(v, 0, 6);
    case 23: return chk(v, 0, 5000);
    case 24: return chk(v, 0, 60000);
    case 25: return chk(v, 0, 0xFFFF);
    case 26: return chk(v, 0, 9999);
    default: return 0;
    }
}

/* ── 写地址校验：模式/运行锁/范围/只读 ─────────────────────── */
static uint8_t ext_check(uint16_t addr, uint16_t val)
{
    uint16_t type = params_device_type();

    /* 公共扩展区 */
    if (addr >= MB_REG_DEVICE_TYPE && addr <= MB_REG_COMMON_END)
    {
        switch (addr)
        {
        case MB_REG_SERIAL_CFG:
            if (running()) return 0x06;
            return chk(val, 0, 2);
        case MB_REG_COMM_POLICY: return chk(val, 0, 1);
        case MB_REG_COMM_TIMEOUT: return chk(val, 100, 60000);
        case MB_REG_ADDR_CFG:
            if (running()) return 0x06;
            return chk(val, 0, 247);
        default: return 0x02; /* 其余公共扩展寄存器只读 */
        }
    }
    /* 命令区：写 1 触发，模式/运行条件不满足按异常码拒绝 */
    if (addr >= MB_CMD_BASE && addr <= MB_CMD_END)
    {
        if (val != 1U) return 0x03;
        if (addr >= MB_CMD_SINGLE_DISCH && addr <= MB_CMD_EMPTYRUN_TOGGLE && type != 0U)
            return 0x04; /* 多头专属命令在螺旋模式下拒绝 */
        if (addr >= MB_CMD_FEED && addr <= MB_CMD_AUTOFEED_TOGGLE && type != 1U)
            return 0x04; /* 螺旋专属命令在多头模式下拒绝 */
        if (running())
        {
            if ((addr >= MB_CMD_SWITCH_MODE && addr <= MB_CMD_LOAD_RECIPE) ||
                addr == MB_CMD_ZERO || addr == MB_CMD_DISCHARGE ||
                addr == MB_CMD_TARE || addr == MB_CMD_CAL)
                return 0x06; /* 运行中禁止校准/切模式/切配方/手动放料 */
        }
        return 0;
    }
    /* 握手与目标参数区 */
    if (addr >= MB_REG_LAST_CMD && addr <= 0x007FU)
    {
        switch (addr)
        {
        case MB_REG_TARGET_TYPE:   return chk(val, 0, 1);
        case MB_REG_TARGET_RECIPE: return chk(val, 0, 20);
        case MB_REG_TARGET_HEAD:   return chk(val, 1, 16);
        case MB_REG_TARGET_GROUP:  return chk(val, 0, 7);
        default: return 0x02;
        }
    }
    /* 多头参数区 */
    if (addr >= MB_REG_MH_BASE && addr < (MB_REG_MH_BASE + MB_REG_MH_COUNT))
    {
        if (type != 0U) return 0x04;
        if (running()) return 0x06;
        return mh_param_check((uint16_t)(addr - MB_REG_MH_BASE), val);
    }
    /* 多头节点区 */
    if (addr >= MB_REG_NODE_BASE && addr < (MB_REG_NODE_BASE + MB_REG_NODE_COUNT))
    {
        uint16_t off = (uint16_t)((addr - MB_REG_NODE_BASE) % 4U);
        if (type != 0U) return 0x04;
        if (off == NODE_REG_WEIGHT) return 0x02; /* 当前重量只读 */
        return 0;
    }
    /* 螺旋参数区 */
    if (addr >= MB_REG_SC_BASE && addr < (MB_REG_SC_BASE + MB_REG_SC_COUNT))
    {
        if (type != 1U) return 0x04;
        if (running()) return 0x06;
        return sc_param_check((uint16_t)(addr - MB_REG_SC_BASE), val);
    }
    /* 配方区 */
    if (addr >= MB_REG_SC_RECIPE_BASE && addr <= MB_REG_EXT_END)
    {
        if (addr < MB_REG_MH_RECIPE_BASE)
        {
            uint16_t rel = (uint16_t)(addr - MB_REG_SC_RECIPE_BASE);
            if (type != 1U) return 0x04;
            if (running()) return 0x06;
            return recipe_check(1U, (uint16_t)(rel % MB_REG_SC_RECIPE_LEN), val);
        }
        else
        {
            uint16_t rel = (uint16_t)(addr - MB_REG_MH_RECIPE_BASE);
            if (type != 0U) return 0x04;
            if (running()) return 0x06;
            return recipe_check(0U, (uint16_t)(rel % MB_REG_MH_RECIPE_LEN), val);
        }
    }
    if (addr >= MB_REG_MH_RECIPE_BASE && addr <= MB_REG_EXT_END) return 0x02;
    if (addr <= MB_REG_RESERVED_END) return 0x02; /* 预留只读 */
    return 0x02;
}

/* ── 公共状态/故障字组装 ───────────────────────────────────── */
static uint16_t mode_status_full(void)
{
    uint16_t st = modbus_legacy_status();
    uint16_t wf = weigh_flags();

    if (wf & WF_STABLE)     st |= STF_STABLE;
    if (wf & WF_ZERO_VALID) st |= STF_ZERO_DONE;
    if (wf & WF_SETTLED)    st |= STF_SETTLED;
    if (modbus_link_ok())   st |= STF_COMM_OK;
    if (params_device_type() == 0U && mode_multihead_can_online())
        st |= STF_CAN_ONLINE;
    return st;
}

static uint16_t mode_fault_code(void)
{
    uint16_t alarm = modbus_alarm_get();
    uint16_t wf = weigh_self_test();

    if (s_estop) return 12;
    if (s_link_fault) return 6;
    if (alarm == 3U) return 3;
    if (wf & (WEIGH_ST_SPI_ERR | WEIGH_ST_NO_FRAME | WEIGH_ST_SAT)) return 2;
    if (params_device_type() == 0U && mode_multihead_can_fault()) return 7; /* CAN 掉线停机 */
    if (head_status() & ST_ALARM) return 5; /* 加料/放料超时归类无料 */
    return 0;
}

static uint16_t mode_fault_bits(void)
{
    uint16_t f = 0;
    uint16_t code = mode_fault_code();

    if (code == 2) f |= (1u << 0);
    if (code == 3) f |= (1u << 1);
    if (code == 5) f |= (1u << 3);
    if (code == 6) f |= (1u << 4);
    if (code == 7) f |= (1u << 5);
    if (code == 12) f |= (1u << 8);
    if (s_link_fault) f |= (1u << 4);
    return f;
}

static uint16_t mode_state_code(void)
{
    uint16_t st = modbus_legacy_status();
    if (st & ST_ALARM) return 7;
    if (st & ST_RUN) return 2;
    if (st & ST_DOOR) return 3;
    if (st & ST_WEIGH_OK) return 1;
    return 0;
}

/* ── 命令执行 ───────────────────────────────────────────────── */
extern params_t g_params;
extern uint8_t  g_params_dirty;

/* 把配方块字段原子展开到当前运行参数（螺旋：20 组×40；多头：8 组×32） */
static void copy_recipe_to_params(uint16_t recipe)
{
    if (params_device_type() == 1U)
    {
        const uint16_t *r = &s_sc_recipe[(recipe - 1U) * MB_REG_SC_RECIPE_LEN];
        g_params.target_weight = r[2];
        s_sc[SC_WORK_MODE] = r[3];
        s_sc[SC_FAST_FREQ] = r[4];
        s_sc[SC_MID_FREQ]  = r[5];
        s_sc[SC_SLOW_FREQ] = r[6];
        s_sc[SC_PULSE_SET_HI] = r[7];
        s_sc[SC_PULSE_SET_LO] = r[8];
        s_sc[SC_PRE_FEED_DELAY_HI] = r[9];
        s_sc[SC_PRE_FEED_DELAY_LO] = r[10];
        s_sc[SC_INTERVAL_BAGS] = r[11];
        s_sc[SC_CORR_EN] = r[12];
        s_sc[SC_CORR_UP] = r[13];
        s_sc[SC_CORR_DOWN] = r[14];
        s_sc[SC_CORR_STRATEGY] = r[15];
        s_sc[SC_CLAMP_DELAY_HI] = r[16];
        s_sc[SC_CLAMP_DELAY_LO] = r[17];
        s_sc[SC_RELEASE_DELAY_HI] = r[18];
        s_sc[SC_RELEASE_DELAY_LO] = r[19];
        s_sc[SC_RELEASE_EN] = r[20];
        s_sc[SC_BOTTLE_OFF_DELAY_HI] = r[21];
        s_sc[SC_BOTTLE_OFF_DELAY_LO] = r[22];
        s_sc[SC_ALLOW_UNLOAD_HI] = r[23];
        s_sc[SC_ALLOW_UNLOAD_LO] = r[24];
        s_sc[SC_ZERO_INTERVAL] = r[25];
        s_sc[SC_BEFORE_SET_DELAY_HI] = r[26];
        s_sc[SC_BEFORE_SET_DELAY_LO] = r[27];
        s_sc[SC_STIR_MODE] = r[28];
        s_sc[SC_STIR_PERIOD_HI] = r[29];
        s_sc[SC_STIR_PERIOD_LO] = r[30];
        s_sc[SC_STIR_RUN_HI] = r[31];
        s_sc[SC_STIR_RUN_LO] = r[32];
        s_sc[SC_STIR_DUTY] = r[33];
        g_params.tol_up = r[34];
        g_params.tol_down = r[35];
        g_params.decel_weight = r[36];
        s_sc[SC_PULSE_PER_REV] = r[37];
        s_sc[SC_AUTO_FEED_EN] = r[38];
    }
    else
    {
        const uint16_t *r = &s_mh_recipe[(recipe - 1U) * MB_REG_MH_RECIPE_LEN];
        g_params.target_weight = r[2];
        g_params.tol_up = r[3];
        g_params.tol_down = r[4];
        g_params.decel_weight = r[5];
        g_params.pwm_main = r[6];
        g_params.pwm_main_mid = r[7];
        g_params.pwm_main_slow = r[8];
        g_params.pwm_sub = r[9];
        s_mh[MH_SUBMODE] = r[10];
        s_mh[MH_GRAIN_WEIGHT] = r[11];
        s_mh[MH_GRAIN_INTERVAL] = r[12];
        s_mh[MH_COUNT_TIME] = r[13];
        s_mh[MH_VIB_CENTER_FREQ] = r[14];
        s_mh[MH_CLEAN_SPEED] = r[15];
        s_mh[MH_DECEL_FREQ_ADJ] = r[16];
        s_mh[MH_MIN_VIB_SPEED] = r[17];
        s_mh[MH_SUB_CENTER_FREQ] = r[18];
        s_mh[MH_SUB_PERIODIC] = r[19];
        s_mh[MH_SUB_STOP_DELAY] = r[20];
        s_mh[MH_SUB_VIB_TIME] = r[21];
        s_mh[MH_DISCH_MODE] = r[22];
        s_mh[MH_JAM_WEIGHT] = r[23];
        s_mh[MH_EMPTY_TIME] = r[24];
        s_mh[MH_GROUP_MASK] = r[25];
        s_mh[MH_GROUP_BAGS] = r[26];
        /* 配方中的编组掩码同步到当前编组表项，保持组表与运行掩码一致 */
        uint16_t cur = s_mh[MH_GROUP_CUR];
        if (cur < MH_GROUP_TABLE_NUM) s_mh[MH_GROUP_TABLE_BASE + cur] = r[25];
    }
    params_clamp();
    pwm_set(PWM_MAIN, g_params.pwm_main);   /* 运行副本切换后同步执行器输出 */
    pwm_set(PWM_SUB,  g_params.pwm_sub);
    weigh_set_compensation((int16_t)g_params.weight_comp);
    g_params_dirty = 1;
}

/* 把当前运行参数写入配方块（标识/版本由本函数固化） */
static void copy_params_to_recipe(uint16_t recipe)
{
    if (params_device_type() == 1U)
    {
        uint16_t *r = &s_sc_recipe[(recipe - 1U) * MB_REG_SC_RECIPE_LEN];
        memset(r, 0, MB_REG_SC_RECIPE_LEN * sizeof(uint16_t));
        r[0] = RECIPE_MARKER;
        r[1] = RECIPE_VER;
        r[2] = g_params.target_weight;
        r[3] = s_sc[SC_WORK_MODE];
        r[4] = s_sc[SC_FAST_FREQ];
        r[5] = s_sc[SC_MID_FREQ];
        r[6] = s_sc[SC_SLOW_FREQ];
        r[7] = s_sc[SC_PULSE_SET_HI];
        r[8] = s_sc[SC_PULSE_SET_LO];
        r[9] = s_sc[SC_PRE_FEED_DELAY_HI];
        r[10] = s_sc[SC_PRE_FEED_DELAY_LO];
        r[11] = s_sc[SC_INTERVAL_BAGS];
        r[12] = s_sc[SC_CORR_EN];
        r[13] = s_sc[SC_CORR_UP];
        r[14] = s_sc[SC_CORR_DOWN];
        r[15] = s_sc[SC_CORR_STRATEGY];
        r[16] = s_sc[SC_CLAMP_DELAY_HI];
        r[17] = s_sc[SC_CLAMP_DELAY_LO];
        r[18] = s_sc[SC_RELEASE_DELAY_HI];
        r[19] = s_sc[SC_RELEASE_DELAY_LO];
        r[20] = s_sc[SC_RELEASE_EN];
        r[21] = s_sc[SC_BOTTLE_OFF_DELAY_HI];
        r[22] = s_sc[SC_BOTTLE_OFF_DELAY_LO];
        r[23] = s_sc[SC_ALLOW_UNLOAD_HI];
        r[24] = s_sc[SC_ALLOW_UNLOAD_LO];
        r[25] = s_sc[SC_ZERO_INTERVAL];
        r[26] = s_sc[SC_BEFORE_SET_DELAY_HI];
        r[27] = s_sc[SC_BEFORE_SET_DELAY_LO];
        r[28] = s_sc[SC_STIR_MODE];
        r[29] = s_sc[SC_STIR_PERIOD_HI];
        r[30] = s_sc[SC_STIR_PERIOD_LO];
        r[31] = s_sc[SC_STIR_RUN_HI];
        r[32] = s_sc[SC_STIR_RUN_LO];
        r[33] = s_sc[SC_STIR_DUTY];
        r[34] = g_params.tol_up;
        r[35] = g_params.tol_down;
        r[36] = g_params.decel_weight;
        r[37] = s_sc[SC_PULSE_PER_REV];
        r[38] = s_sc[SC_AUTO_FEED_EN];
    }
    else
    {
        uint16_t *r = &s_mh_recipe[(recipe - 1U) * MB_REG_MH_RECIPE_LEN];
        memset(r, 0, MB_REG_MH_RECIPE_LEN * sizeof(uint16_t));
        r[0] = RECIPE_MARKER;
        r[1] = RECIPE_VER;
        r[2] = g_params.target_weight;
        r[3] = g_params.tol_up;
        r[4] = g_params.tol_down;
        r[5] = g_params.decel_weight;
        r[6] = g_params.pwm_main;
        r[7] = g_params.pwm_main_mid;
        r[8] = g_params.pwm_main_slow;
        r[9] = g_params.pwm_sub;
        r[10] = s_mh[MH_SUBMODE];
        r[11] = s_mh[MH_GRAIN_WEIGHT];
        r[12] = s_mh[MH_GRAIN_INTERVAL];
        r[13] = s_mh[MH_COUNT_TIME];
        r[14] = s_mh[MH_VIB_CENTER_FREQ];
        r[15] = s_mh[MH_CLEAN_SPEED];
        r[16] = s_mh[MH_DECEL_FREQ_ADJ];
        r[17] = s_mh[MH_MIN_VIB_SPEED];
        r[18] = s_mh[MH_SUB_CENTER_FREQ];
        r[19] = s_mh[MH_SUB_PERIODIC];
        r[20] = s_mh[MH_SUB_STOP_DELAY];
        r[21] = s_mh[MH_SUB_VIB_TIME];
        r[22] = s_mh[MH_DISCH_MODE];
        r[23] = s_mh[MH_JAM_WEIGHT];
        r[24] = s_mh[MH_EMPTY_TIME];
        r[25] = s_mh[MH_GROUP_MASK];
        r[26] = s_mh[MH_GROUP_BAGS];
    }
}

static uint8_t recipe_valid(uint16_t recipe, uint8_t is_sc)
{
    const uint16_t *p;
    if (is_sc)
    {
        if (recipe < 1U || recipe > MB_REG_SC_RECIPE_NUM) return 0;
        p = &s_sc_recipe[(recipe - 1U) * MB_REG_SC_RECIPE_LEN];
    }
    else
    {
        if (recipe < 1U || recipe > MB_REG_MH_RECIPE_NUM) return 0;
        p = &s_mh_recipe[(recipe - 1U) * MB_REG_MH_RECIPE_LEN];
    }
    return (p[0] == RECIPE_MARKER && p[1] == RECIPE_VER) ? 1U : 0U;
}

static uint8_t cmd_exec(uint16_t addr, uint16_t *res)
{
    uint16_t type = params_device_type();

    switch (addr)
    {
    case MB_CMD_START:
        if (cal_busy()) { *res = MB_RES_BUSY; return 0; }
        if (type == 0U)
        {
            head_start();
            *res = MB_RES_OK;
        }
        else
        {
            *res = mode_screw_start(); /* 螺旋：返回实际结果码 */
        }
        return 0;

    case MB_CMD_STOP:
        head_stop();
        *res = MB_RES_OK;
        return 0;

    case MB_CMD_ESTOP:
        head_force_stop();
        safety_off_all();
        s_estop = 1U;
        *res = MB_RES_OK;
        return 0;

    case MB_CMD_RESET:
        head_reset();
        s_estop = 0U;
        s_link_fault = 0U;
        *res = MB_RES_OK;
        return 0;

    case MB_CMD_ZERO:
    case MB_CMD_TARE:
        if (cal_busy()) { *res = MB_RES_BUSY; return 0; }
        weigh_tare();
        *res = MB_RES_OK;
        return 0;

    case MB_CMD_CLR_COUNT:
        modbus_count_clear();
        *res = MB_RES_OK;
        return 0;

    case MB_CMD_DISCHARGE:
        if (type != 0U) { *res = MB_RES_OTHER; return 0; }
        head_discharge();
        *res = MB_RES_OK;
        return 0;

    case MB_CMD_CLEAR_MAT:
        if (type == 0U) mode_multihead_clear_material();
        else mode_screw_clear_material();
        *res = MB_RES_OK;
        return 0;

    case MB_CMD_SAVE:
    {
        uint8_t fail = params_save();
        if (type == 0U) fail |= mode_multihead_save_flash();
        else fail |= mode_screw_save_flash();
        *res = fail ? MB_RES_FLASH_FAIL : MB_RES_OK;
        return 0;
    }

    case MB_CMD_DEFAULT:
        params_restore_default();
        mode_defaults();
        recipe_defaults();
        mode_multihead_on_defaults();
        mode_screw_on_defaults();
        *res = MB_RES_OK;
        return 0;

    case MB_CMD_CAL:
    {
        uint16_t ref = modbus_cal_ref_get();
        if (cal_busy()) { *res = MB_RES_BUSY; return 0; }
        if (ref == 0U) { *res = MB_RES_RANGE; return 0x03; }
        weigh_calibrate(ref);
        *res = MB_RES_OK;
        return 0;
    }

    case MB_CMD_SWITCH_MODE:
    {
        if (s_target_type > 1U) { *res = MB_RES_RANGE; return 0x03; }
        if (cal_busy()) { *res = MB_RES_BUSY; return 0x06; }
        if (type == s_target_type) { *res = MB_RES_OK; return 0; }
        /* 先停止当前状态机并安全关断所有输出，再切换并持久化，失败回滚原模式 */
        head_force_stop();
        safety_off_all();
        params_set_device_type((uint8_t)s_target_type);
        if (params_save() != 0)
        {
            params_set_device_type((uint8_t)type);
            mode_multihead_mode_changed();
            mode_screw_mode_changed();
            *res = MB_RES_FLASH_FAIL;
            return 0;
        }
        mode_multihead_mode_changed();
        mode_screw_mode_changed();
        *res = MB_RES_OK;
        return 0;
    }

    case MB_CMD_APPLY_RECIPE:
    case MB_CMD_LOAD_RECIPE:
    {
        uint8_t is_sc = (type == 1U) ? 1U : 0U;
        uint16_t max = is_sc ? MB_REG_SC_RECIPE_NUM : MB_REG_MH_RECIPE_NUM;
        uint16_t recipe = s_target_recipe;
        if (recipe < 1U || recipe > max || !recipe_valid(recipe, is_sc))
        {
            *res = MB_RES_RANGE;
            return 0x03;
        }
        copy_recipe_to_params(recipe);
        if (type == 0U) mode_multihead_sync_outputs();
        if (addr == MB_CMD_APPLY_RECIPE)
        {
            params_set_current_recipe((uint8_t)recipe);
            uint8_t fail = params_save();
            if (type == 0U) fail |= mode_multihead_save_flash();
            else fail |= mode_screw_save_flash();
            if (fail) { *res = MB_RES_FLASH_FAIL; return 0; }
        }
        *res = MB_RES_OK;
        return 0;
    }

    case MB_CMD_SAVE_RECIPE:
    {
        uint8_t is_sc = (type == 1U) ? 1U : 0U;
        uint16_t max = is_sc ? MB_REG_SC_RECIPE_NUM : MB_REG_MH_RECIPE_NUM;
        if (s_target_recipe < 1U || s_target_recipe > max)
        {
            *res = MB_RES_RANGE;
            return 0x03;
        }
        copy_params_to_recipe(s_target_recipe);
        if (type == 0U && mode_multihead_save_flash() != 0)
        {
            *res = MB_RES_FLASH_FAIL;
            return 0;
        }
        if (type == 1U && mode_screw_save_flash() != 0)
        {
            *res = MB_RES_FLASH_FAIL;
            return 0;
        }
        *res = MB_RES_OK;
        return 0;
    }

    /* 多头专属指令（0x50~0x57），模式校验已在 ext_check 完成 */
    case MB_CMD_SINGLE_DISCH:
        mode_multihead_discharge_single(s_target_head);
        *res = MB_RES_OK;
        return 0;
    case MB_CMD_ALL_DISCH:
        mode_multihead_discharge_all();
        *res = MB_RES_OK;
        return 0;
    case MB_CMD_GROUP_DISCH:
    {
        uint16_t g = s_target_group;
        uint16_t mask = (g < MH_GROUP_TABLE_NUM)
                      ? s_mh[MH_GROUP_TABLE_BASE + g] : 0U;
        if (mask != 0U)
        {
            mode_multihead_select_group((uint8_t)g); /* 先切换到目标组再放料 */
        }
        else
        {
            mask = mode_mh_param_get(MH_GROUP_MASK);
        }
        mode_multihead_discharge_group(mask);
        *res = MB_RES_OK;
        return 0;
    }
    case MB_CMD_LOOP_TOGGLE:
    case MB_CMD_GLOOP_TOGGLE:
    case MB_CMD_SEQ_TOGGLE:
    case MB_CMD_LINKTEST_TOGGLE:
    case MB_CMD_EMPTYRUN_TOGGLE:
        mode_multihead_toggle(addr);
        *res = MB_RES_OK;
        return 0;

    /* 螺旋专属指令（0x58~0x5E），模式校验已在 ext_check 完成 */
    case MB_CMD_FEED:
        mode_screw_feed_toggle();
        *res = MB_RES_OK;
        return 0;
    case MB_CMD_STIR_TOGGLE:
        mode_screw_stir_toggle();
        *res = MB_RES_OK;
        return 0;
    case MB_CMD_SET_CONFIRM:
        *res = mode_screw_set_confirm();
        return 0;
    case MB_CMD_MAN_CLAMP:
        mode_screw_manual_clamp();
        *res = MB_RES_OK;
        return 0;
    case MB_CMD_MAN_RELEASE:
        mode_screw_manual_release();
        *res = MB_RES_OK;
        return 0;
    case MB_CMD_MAN_UNLOAD:
        mode_screw_manual_unload();
        *res = MB_RES_OK;
        return 0;
    case MB_CMD_AUTOFEED_TOGGLE:
        mode_screw_autofeed_toggle();
        *res = MB_RES_OK;
        return 0;
    default:
        *res = MB_RES_OTHER;
        return 0;
    }
}

/* ── 扩展寄存器读 ───────────────────────────────────────────── */
static uint8_t ext_read(uint16_t addr, uint16_t *val)
{
    if (!val) return 0x02;

    /* 公共扩展区 */
    if (addr <= MB_REG_COMMON_END && addr >= MB_REG_DEVICE_TYPE)
    {
        switch (addr)
        {
        case MB_REG_DEVICE_TYPE:  *val = params_device_type(); break;
        case MB_REG_STATUS_FULL:  *val = mode_status_full(); break;
        case MB_REG_MODE_STATE:   *val = mode_state_code(); break;
        case MB_REG_FAULT_CODE:   *val = mode_fault_code(); break;
        case MB_REG_FAULT_LOW:    *val = mode_fault_bits(); break;
        case MB_REG_FAULT_HIGH:   *val = 0; break;
        case MB_REG_WEIGH_FLAGS:  *val = weigh_flags(); break;
        case MB_REG_WEIGHT32_HI:
        case MB_REG_WEIGHT32_LO:
        {
            uint32_t w = (uint32_t)(int32_t)weigh_centi_grams();
            *val = (addr == MB_REG_WEIGHT32_HI) ? (uint16_t)(w >> 16) : (uint16_t)(w & 0xFFFF);
            break;
        }
        case MB_REG_COUNT32_HI:
        case MB_REG_COUNT32_LO:
        {
            uint32_t c = modbus_count32_get();
            *val = (addr == MB_REG_COUNT32_HI) ? (uint16_t)(c >> 16) : (uint16_t)(c & 0xFFFF);
            break;
        }
        case MB_REG_RECIPE_CUR:   *val = params_current_recipe(); break;
        case MB_REG_CAL_STATE:    *val = weigh_cal_state(); break;
        case MB_REG_SERIAL_CFG:   *val = params_serial_cfg(); break;
        case MB_REG_FW_VERSION:   *val = FW_VER_MAIN; break;
        case MB_REG_FW_BUILD:     *val = FW_VER_BUILD; break;
        case MB_REG_CRC_ERR_CNT:  *val = (uint16_t)modbus_crc_error_count(); break;
        case MB_REG_FRAME_ERR_CNT:*val = (uint16_t)modbus_frame_error_count(); break;
        case MB_REG_COMM_POLICY:  *val = params_comm_policy(); break;
        case MB_REG_COMM_TIMEOUT: *val = params_comm_timeout_ms(); break;
        case MB_REG_RESET_REASON: *val = 0; break;
        case MB_REG_LOG_EVENT:    *val = 0; break;
        case MB_REG_STORAGE_VER:  *val = 0x0100U; break;
        case MB_REG_PARAM_CRC:    *val = 0; break;
        case MB_REG_ADDR_CFG:     *val = s_addr_cfg; break;
        default: *val = 0; break;
        }
        return 0;
    }
    /* 命令区读恒 0（写 1 触发、执行后自动清零） */
    if (addr >= MB_CMD_BASE && addr <= MB_CMD_END) { *val = 0; return 0; }
    /* 握手与目标参数区 */
    if (addr >= MB_REG_LAST_CMD && addr <= 0x007FU)
    {
        switch (addr)
        {
        case MB_REG_LAST_CMD:    *val = s_last_cmd; break;
        case MB_REG_LAST_RESULT: *val = s_last_result; break;
        case MB_REG_CMD_SEQ:     *val = s_cmd_seq; break;
        case MB_REG_CMD_BUSY:    *val = (cal_busy() || s_estop) ? 1U : 0U; break;
        case MB_REG_BOOT_COUNT:  *val = s_boot_count; break;
        case MB_REG_PROTO_VER:   *val = PROTO_VER; break;
        case MB_REG_TARGET_TYPE: *val = s_target_type; break;
        case MB_REG_TARGET_RECIPE:*val = s_target_recipe; break;
        case MB_REG_TARGET_HEAD: *val = s_target_head; break;
        case MB_REG_TARGET_GROUP:*val = s_target_group; break;
        default: *val = 0; break;
        }
        return 0;
    }
    if (addr >= MB_REG_MH_BASE && addr < (MB_REG_MH_BASE + MB_REG_MH_COUNT))
    {
        uint16_t off = (uint16_t)(addr - MB_REG_MH_BASE);
        if (!mode_multihead_read_mh(off, val)) *val = s_mh[off];
        return 0;
    }
    if (addr >= MB_REG_NODE_BASE && addr < (MB_REG_NODE_BASE + MB_REG_NODE_COUNT))
    {
        *val = s_nodes[addr - MB_REG_NODE_BASE];
        return 0;
    }
    if (addr >= MB_REG_SC_BASE && addr < (MB_REG_SC_BASE + MB_REG_SC_COUNT))
    {
        uint16_t off = (uint16_t)(addr - MB_REG_SC_BASE);
        if (!mode_screw_read_sc(off, val)) *val = s_sc[off];
        return 0;
    }
    if (addr >= MB_REG_SC_RECIPE_BASE && addr < MB_REG_MH_RECIPE_BASE)
    {
        *val = s_sc_recipe[addr - MB_REG_SC_RECIPE_BASE];
        return 0;
    }
    if (addr >= MB_REG_MH_RECIPE_BASE && addr <= MB_REG_EXT_END)
    {
        *val = s_mh_recipe[addr - MB_REG_MH_RECIPE_BASE];
        return 0;
    }
    if (addr <= MB_REG_RESERVED_END) { *val = 0; return 0; }
    return 0x02;
}

/* ── 扩展寄存器写 ───────────────────────────────────────────── */
static uint8_t ext_write(uint16_t addr, uint16_t val)
{
    /* 命令区：写 1 触发，记录握手与执行结果 */
    if (addr >= MB_CMD_BASE && addr <= MB_CMD_END)
    {
        if (val != 1U) return 0x03;
        uint16_t res = MB_RES_OK;
        s_last_cmd = addr;
        uint8_t ex = cmd_exec(addr, &res);
        s_last_result = res;
        if (ex == 0 && res == MB_RES_OK) s_cmd_seq++;
        return ex;
    }
    /* 公共扩展区 R/W */
    switch (addr)
    {
    case MB_REG_SERIAL_CFG:
        params_set_serial_cfg((uint8_t)val);
        return 0;
    case MB_REG_COMM_POLICY:
        params_set_comm_policy((uint8_t)val);
        return 0;
    case MB_REG_COMM_TIMEOUT:
        params_set_comm_timeout_ms(val);
        return 0;
    case MB_REG_ADDR_CFG:
        s_addr_cfg = val;
        modbus_set_addr(val ? (uint8_t)val : (uint8_t)(dip_addr() + 1U));
        return 0;
    default: break;
    }
    if (addr >= MB_REG_TARGET_TYPE && addr <= MB_REG_TARGET_GROUP)
    {
        switch (addr)
        {
        case MB_REG_TARGET_TYPE:   s_target_type = val; break;
        case MB_REG_TARGET_RECIPE: s_target_recipe = val; break;
        case MB_REG_TARGET_HEAD:   s_target_head = val; break;
        case MB_REG_TARGET_GROUP:  s_target_group = val; break;
        default: break;
        }
        return 0;
    }
    if (addr >= MB_REG_MH_BASE && addr < (MB_REG_MH_BASE + MB_REG_MH_COUNT))
    {
        uint16_t off = (uint16_t)(addr - MB_REG_MH_BASE);
        s_mh[off] = val;
        mode_multihead_param_written(off, val); /* 组号/组掩码/测试标志联动 */
        mode_multihead_sync_outputs(); /* 频率/占空比立即跟随新参数（运行中已被拒绝写） */
        return 0;
    }
    if (addr >= MB_REG_NODE_BASE && addr < (MB_REG_NODE_BASE + MB_REG_NODE_COUNT))
    {
        s_nodes[addr - MB_REG_NODE_BASE] = val;
        return 0;
    }
    if (addr >= MB_REG_SC_BASE && addr < (MB_REG_SC_BASE + MB_REG_SC_COUNT))
    {
        uint16_t off = (uint16_t)(addr - MB_REG_SC_BASE);
        s_sc[off] = val;
        mode_screw_param_written(off, val);
        return 0;
    }
    if (addr >= MB_REG_SC_RECIPE_BASE && addr < MB_REG_MH_RECIPE_BASE)
    {
        s_sc_recipe[addr - MB_REG_SC_RECIPE_BASE] = val;
        return 0;
    }
    if (addr >= MB_REG_MH_RECIPE_BASE && addr <= MB_REG_EXT_END)
    {
        s_mh_recipe[addr - MB_REG_MH_RECIPE_BASE] = val;
        return 0;
    }
    return 0x02;
}

/* 通信超时：按策略安全停机；恢复后不自动重启，需复位/重新启动 */
static uint16_t comm_timeout_cb(void)
{
    return params_comm_timeout_ms();
}

static void on_link_lost(void)
{
    if (params_comm_policy() == 0U) return; /* 0=保持，仅链路标志变 0 */
    head_force_stop();
    safety_off_all();
    s_link_fault = 1U;
}

static void on_link_restored(void)
{
    /* 链路恢复只清通信丢失状态，安全停机故障保持到复位命令 */
}

static const mb_ext_hooks_t s_ext_hooks = {
    .read             = ext_read,
    .check            = ext_check,
    .write            = ext_write,
    .comm_timeout_ms  = comm_timeout_cb,
    .on_link_lost     = on_link_lost,
    .on_link_restored = on_link_restored,
};

void mode_init(void)
{
    mode_defaults();
    recipe_defaults();
    s_last_cmd = 0;
    s_last_result = MB_RES_OK;
    s_cmd_seq = 0;
    s_boot_count++;
    s_target_type = params_device_type();
    s_target_recipe = params_current_recipe();
    s_target_head = 1;
    s_target_group = 0;
    s_estop = 0;
    s_link_fault = 0;
    s_addr_cfg = 0;
    modbus_register_ext(&s_ext_hooks);
    mode_multihead_init(); /* Flash 多头参数/配方加载 + CAN 初始化（无记录保持默认值） */
    mode_screw_init();     /* Flash 螺旋参数/20 组配方加载（无记录保持默认值） */
}

uint16_t mode_device_type(void)
{
    return params_device_type();
}

uint16_t mode_mh_param_get(uint16_t off)
{
    return (off < MODE_MAX_MH) ? s_mh[off] : 0U;
}

void mode_mh_param_set(uint16_t off, uint16_t val)
{
    if (off < MODE_MAX_MH) s_mh[off] = val;
}

uint16_t mode_node_reg_get(uint16_t idx)
{
    return (idx < MODE_MAX_NODES) ? s_nodes[idx] : 0U;
}

void mode_node_reg_set(uint16_t idx, uint16_t val)
{
    if (idx < MODE_MAX_NODES) s_nodes[idx] = val;
}

uint16_t mode_mh_recipe_get(uint16_t idx)
{
    return (idx < MODE_MH_RECIPE) ? s_mh_recipe[idx] : 0U;
}

void mode_mh_recipe_set(uint16_t idx, uint16_t val)
{
    if (idx < MODE_MH_RECIPE) s_mh_recipe[idx] = val;
}

uint16_t mode_sc_param_get(uint16_t off)
{
    return (off < MODE_MAX_SC) ? s_sc[off] : 0U;
}

void mode_sc_param_set(uint16_t off, uint16_t val)
{
    if (off < MODE_MAX_SC) s_sc[off] = val;
}

uint16_t mode_sc_recipe_get(uint16_t idx)
{
    return (idx < MODE_MAX_RECIPE) ? s_sc_recipe[idx] : 0U;
}

void mode_sc_recipe_set(uint16_t idx, uint16_t val)
{
    if (idx < MODE_MAX_RECIPE) s_sc_recipe[idx] = val;
}

uint16_t mode_target_head(void) { return s_target_head; }
uint16_t mode_target_group(void) { return s_target_group; }
