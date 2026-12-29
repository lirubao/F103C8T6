/**
 * @file  params.c
 * @brief 工艺参数的默认值、量程钳制与 Flash 双备份保存
 */
#include <string.h>
#include <stddef.h>
#include "stm32f1xx_hal.h"
#include "crc16.h"
#include "modbus.h"
#include "pwm.h"
#include "uart.h"
#include "wdg.h"
#include "weigh.h"
#include "params.h"
#include "mode.h"
#include "mode_multihead.h"
#include "mode_screw.h"

/* 新存储布局：系统参数双备份各占 1 页（1 KB） */
#define PARAMS_FLASH_A       0x0800E000U
#define PARAMS_FLASH_B       0x0800E400U
#define PARAMS_LEGACY_ADDR   0x0800FC00U /* 旧固件单页参数位置，仅用于升级迁移 */

#define PARAMS_MAGIC         0x50415241U /* 旧格式 "PARA" */
#define PERSIST_MAGIC        0x46433250U /* 新格式 "P2CF"（小端存储） */
#define PERSIST_STRUCT_VER   0x0100U     /* 当前记录结构版本 */
#define PARAMS_COMM_TIMEOUT_DEF 3000U    /* 通信超时默认 3 s */

/* 新参数记录：magic/版本/序号/长度 + 扩展字段 + 旧 13 项参数 + 校准 + CRC */
typedef struct
{
    uint32_t    magic;          /* PERSIST_MAGIC */
    uint16_t    struct_ver;     /* 结构版本，用于迁移 */
    uint16_t    seq;            /* 写入序号，越大越新 */
    uint16_t    payload_len;    /* 整条记录长度（字节） */
    uint16_t    device_type;    /* 0=多头 1=螺旋 */
    uint16_t    current_recipe; /* 当前配方号 */
    uint16_t    serial_cfg;     /* 串口配置编码，见 uart.h */
    uint16_t    comm_policy;    /* 通信故障策略：0=保持 1=安全停机 */
    uint16_t    comm_timeout_ms;/* 通信超时阈值 ms */
    params_t    param;          /* 旧 13 项工艺参数（与 Modbus 0~12 对齐） */
    weigh_cal_t cal;            /* 称重校准块 */
    uint16_t    crc;            /* CRC16 覆盖本字段之前的所有字节 */
} params_record_t;

/* 旧固件单页布局，仅用于首次升级迁移读取 */
typedef struct
{
    uint32_t    magic;
    params_t    param;
    weigh_cal_t cal;
    uint16_t    crc;
} params_legacy_t;

/* 出厂默认值，按说明书典型工况预设，现场按物料调整 */
static const params_t s_default = {
    .target_weight = 500, /* 50.0 g */
    .tol_up        = 10,  /* +1.0 g */
    .tol_down      = 10,  /* -1.0 g */
    .decel_weight  = 100, /* 剩 10 g 开始减速 */
    .pwm_main      = 800, /* 快加 80% */
    .pwm_main_mid  = 500, /* 中加 50% */
    .pwm_main_slow = 300, /* 慢加 30% */
    .pwm_sub       = 500, /* 补料振动 50% */
    .door_open_ms  = 300, /* 开门放料 300 ms */
    .settle_ms     = 500, /* 关门后稳定 500 ms */
    .weight_comp   = 0,   /* 无补偿 */
    .step_speed    = 500, /* 500 脉冲/s */
    .step_jog      = 100,
};

params_t g_params;
uint8_t  g_params_dirty;

static weigh_cal_t s_cal;            /* 称重校准运行副本，随参数一同落盘 */
static uint16_t    s_seq;            /* 当前有效记录序号 */
static int8_t      s_active_bank = -1; /* 0=A 1=B -1=无有效新记录 */
static uint16_t    s_device_type;
static uint16_t    s_current_recipe;
static uint16_t    s_serial_cfg = UART_CFG_DEFAULT;
static uint16_t    s_comm_policy;
static uint16_t    s_comm_timeout_ms = PARAMS_COMM_TIMEOUT_DEF;

const weigh_cal_t *params_cal_get(void) { return &s_cal; }

void params_cal_update(const weigh_cal_t *cal)
{
    if (!cal) return;
    s_cal = *cal;
    (void)params_save(); /* 校准成功事件：与工艺参数一起原子写入另一备份 */
}

/* 参数变更后：钳制 + 同步 PWM 占空比与称重补偿（app → bsp 单向） */
static void sync_outputs(void)
{
    pwm_set(PWM_MAIN, g_params.pwm_main);
    pwm_set(PWM_SUB,  g_params.pwm_sub);
    /* 重量补偿单位 0.01 g，直接交给称重模块参与换算 */
    weigh_set_compensation((int16_t)g_params.weight_comp);
}

void params_clamp(void)
{
    if (g_params.pwm_main      > 1000) g_params.pwm_main      = 1000;
    if (g_params.pwm_main_mid  > 1000) g_params.pwm_main_mid  = 1000;
    if (g_params.pwm_main_slow > 1000) g_params.pwm_main_slow = 1000;
    if (g_params.pwm_sub       > 1000) g_params.pwm_sub       = 1000;
    if (g_params.tol_up        > 500)  g_params.tol_up        = 500;
    if (g_params.tol_down      > 500)  g_params.tol_down      = 500;
    if (g_params.door_open_ms  < 50)   g_params.door_open_ms  = 50;
    if (g_params.door_open_ms  > 5000) g_params.door_open_ms  = 5000;
    if (g_params.settle_ms     > 5000) g_params.settle_ms     = 5000;
    if (g_params.weight_comp   > 1000) g_params.weight_comp   = 1000;
    if (g_params.step_speed    > 20000) g_params.step_speed   = 20000;
    if (g_params.step_jog      > 10000) g_params.step_jog     = 10000;

    /* 扩展字段范围约束，避免坏数据进入运行逻辑 */
    if (s_device_type > 1U)                        s_device_type = 0U;
    if (s_serial_cfg > UART_CFG_115200_8E1)        s_serial_cfg = UART_CFG_DEFAULT;
    if (s_comm_policy > 1U)                        s_comm_policy = 0U;
    if (s_comm_timeout_ms < 100U)                  s_comm_timeout_ms = PARAMS_COMM_TIMEOUT_DEF;
}

void params_restore_default(void)
{
    g_params = s_default;
    g_params_dirty = 1;
    params_clamp();
    sync_outputs(); /* 默认值立即生效（运行副本） */
}

/* 重置扩展字段为默认（首次上电/记录损坏时） */
static void extras_reset_default(void)
{
    s_device_type    = 0U; /* 默认多头模式 */
    s_current_recipe = 0U;
    s_serial_cfg     = UART_CFG_DEFAULT;
    s_comm_policy    = 0U;
    s_comm_timeout_ms = PARAMS_COMM_TIMEOUT_DEF;
}

/* 序号比较：处理 uint16 回绕，a 比 b 新返回 1 */
static uint8_t seq_is_newer(uint16_t a, uint16_t b)
{
    return ((int16_t)(a - b) > 0) ? 1U : 0U;
}

/* 校验 Flash 中一条新格式记录：magic、版本、长度、CRC */
static uint8_t record_valid(uint32_t addr, uint16_t *seq_out)
{
    const params_record_t *r = (const params_record_t *)addr;

    if (r->magic != PERSIST_MAGIC)                return 0;
    if (r->struct_ver != PERSIST_STRUCT_VER)      return 0;
    if (r->payload_len != (uint16_t)sizeof(params_record_t)) return 0;
    if (r->crc != crc16_modbus((const uint8_t *)r,
                               (uint16_t)offsetof(params_record_t, crc))) return 0;
    if (seq_out) *seq_out = r->seq;
    return 1;
}

/* 把 Flash 记录装入运行副本 */
static void record_apply(const params_record_t *r)
{
    g_params          = r->param;
    s_cal             = r->cal;
    s_seq             = r->seq;
    s_device_type     = r->device_type;
    s_current_recipe  = r->current_recipe;
    s_serial_cfg      = r->serial_cfg;
    s_comm_policy     = r->comm_policy;
    s_comm_timeout_ms = r->comm_timeout_ms;
    params_clamp();
}

/* 旧固件单页记录是否有效（magic "PARA" + CRC16） */
static uint8_t legacy_valid(void)
{
    const params_legacy_t *old = (const params_legacy_t *)PARAMS_LEGACY_ADDR;

    if (old->magic != PARAMS_MAGIC) return 0;
    if (old->crc != crc16_modbus((const uint8_t *)old,
                                 (uint16_t)offsetof(params_legacy_t, crc))) return 0;
    return 1;
}

void params_load(void)
{
    uint16_t seq_a = 0, seq_b = 0;
    uint8_t ok_a = record_valid(PARAMS_FLASH_A, &seq_a);
    uint8_t ok_b = record_valid(PARAMS_FLASH_B, &seq_b);

    if (ok_a || ok_b)
    {
        /* 两边都有效时取 seq 较新者；单边有效直接使用 */
        int8_t pick;
        if (ok_a && ok_b) pick = seq_is_newer(seq_b, seq_a) ? 1 : 0;
        else              pick = ok_b ? 1 : 0;

        const params_record_t *r = (const params_record_t *)
            ((pick == 0) ? PARAMS_FLASH_A : PARAMS_FLASH_B);
        record_apply(r);
        s_active_bank = pick;
        g_params_dirty = 0;
        return;
    }

    if (legacy_valid())
    {
        /* 首次升级：从旧单页迁移到新双备份格式，保留原参数与校准 */
        const params_legacy_t *old = (const params_legacy_t *)PARAMS_LEGACY_ADDR;
        g_params = old->param;
        s_cal    = old->cal;
        extras_reset_default();
        s_seq = 0;
        s_active_bank = -1;
        g_params_dirty = 1;
        params_clamp();
        if (params_save() == 0) g_params_dirty = 0; /* 迁移成功即落盘 */
        return;
    }

    /* 无有效记录：默认参数 + 未标定，等 HMI 下发后再保存 */
    g_params = s_default;
    s_cal    = (weigh_cal_t){0};
    extras_reset_default();
    s_seq = 0;
    s_active_bank = -1;
    g_params_dirty = 0;
    params_clamp();
}

uint8_t params_save(void)
{
    params_record_t image = {0}; /* 清零填充字节，保证 CRC 覆盖内容确定 */
    FLASH_EraseInitTypeDef erase = {0};
    uint32_t page_error = 0;

    /* 组装镜像：先填头部与扩展字段，再放参数/校准，最后算 CRC */
    image.magic           = PERSIST_MAGIC;
    image.struct_ver      = PERSIST_STRUCT_VER;
    image.seq             = (uint16_t)(s_seq + 1U);
    image.payload_len     = (uint16_t)sizeof(params_record_t);
    image.device_type     = s_device_type;
    image.current_recipe  = s_current_recipe;
    image.serial_cfg      = s_serial_cfg;
    image.comm_policy     = s_comm_policy;
    image.comm_timeout_ms = s_comm_timeout_ms;
    image.param           = g_params;
    image.cal             = s_cal;
    image.crc             = crc16_modbus((const uint8_t *)&image,
                                         (uint16_t)offsetof(params_record_t, crc));

    /* 目标 bank 永远选非当前有效 bank；无有效记录时写 A */
    uint8_t  target = (s_active_bank == 0) ? 1U : 0U;
    uint32_t addr   = (target == 0U) ? PARAMS_FLASH_A : PARAMS_FLASH_B;

    wdg_feed();
    HAL_FLASH_Unlock();

    erase.TypeErase   = FLASH_TYPEERASE_PAGES;
    erase.PageAddress = addr;
    erase.NbPages     = 1;
    if (HAL_FLASHEx_Erase(&erase, &page_error) != HAL_OK)
    {
        HAL_FLASH_Lock();
        return 1; /* 旧 bank 仍完整有效 */
    }

    const uint16_t *src = (const uint16_t *)&image;
    for (uint32_t i = 0; i < sizeof(params_record_t) / 2U; i++)
    {
        if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD,
                              addr + i * 2U, src[i]) != HAL_OK)
        {
            HAL_FLASH_Lock();
            return 1; /* 写入中断：另一 bank 仍可恢复 */
        }
    }
    HAL_FLASH_Lock();
    wdg_feed();

    /* 读回校验：失败不切换当前 bank，确保至少有旧数据可恢复 */
    if (!record_valid(addr, NULL)) return 1;

    s_active_bank = (int8_t)target;
    s_seq = image.seq;
    g_params_dirty = 0;
    return 0;
}

/* ═══════════════════════════════════════════════════════════════════
 * modbus 协议层钩子：让 mid/modbus 不直接依赖 app/params 的任何符号
 * 字段顺序严格对齐 Modbus 参数区 0~12
 * ═══════════════════════════════════════════════════════════════════ */

static uint8_t  hk_is_dirty(void)            { return g_params_dirty; }
static uint8_t  hk_do_save(void)
{
    /* 旧 HMI 线圈 7 保存时按当前工艺同时保存多头/螺旋参数配方 */
    uint8_t fail = params_save();
    if (mode_device_type() == 0U) fail |= mode_multihead_save_flash();
    else fail |= mode_screw_save_flash();
    return fail;
}
static void     hk_restore_default(void)     { params_restore_default(); }

static uint16_t hk_param_read(uint16_t addr)
{
    /* params_t 全为 uint16 无填充，字段顺序与寄存器 0~12 一致 */
    if (addr >= PARAM_REG_NUM) return 0;
    return ((uint16_t *)&g_params)[addr];
}

/* 旧参数区 0~12 的范围表：HMI 越界写直接拒绝（返回异常 0x03） */
static const uint16_t s_param_min[PARAM_REG_NUM] = {
    0, 0, 0, 0, 0, 0, 0, 0, 50, 0, 0, 2, 0
};
static const uint16_t s_param_max[PARAM_REG_NUM] = {
    60000, 500, 500, 60000, 1000, 1000, 1000, 1000, 5000, 5000, 1000, 20000, 10000
};

static uint8_t hk_param_check(uint16_t addr, uint16_t val)
{
    if (addr >= PARAM_REG_NUM) return 1;
    return (val < s_param_min[addr] || val > s_param_max[addr]) ? 1U : 0U;
}

static uint8_t hk_param_write(uint16_t addr, uint16_t val)
{
    if (addr >= PARAM_REG_NUM) return 1;
    if (hk_param_check(addr, val)) return 1; /* 越界不落盘 */
    ((uint16_t *)&g_params)[addr] = val;
    g_params_dirty = 1;
    params_clamp();   /* 兜底钳制 */
    sync_outputs();   /* PWM 占空比与称重补偿同步到 bsp */
    return 0;
}

static const mb_params_hooks_t s_hooks = {
    .is_dirty           = hk_is_dirty,
    .do_save            = hk_do_save,
    .do_restore_default = hk_restore_default,
    .param_read         = hk_param_read,
    .param_write        = hk_param_write,
    .param_check        = hk_param_check,
};

/* ── 扩展持久化字段访问器 ─────────────────────────────────── */

uint16_t params_device_type(void) { return s_device_type; }

void params_set_device_type(uint16_t type)
{
    if (type > 1U || s_device_type == type) return;
    s_device_type = type;
    g_params_dirty = 1;
}

uint16_t params_current_recipe(void) { return s_current_recipe; }

void params_set_current_recipe(uint16_t idx)
{
    if (s_current_recipe == idx) return;
    s_current_recipe = idx;
    g_params_dirty = 1;
}

uint16_t params_serial_cfg(void) { return s_serial_cfg; }

void params_set_serial_cfg(uint16_t cfg)
{
    if (cfg > UART_CFG_115200_8E1 || s_serial_cfg == cfg) return;
    s_serial_cfg = cfg;
    g_params_dirty = 1;
}

uint16_t params_comm_policy(void) { return s_comm_policy; }

void params_set_comm_policy(uint16_t policy)
{
    if (policy > 1U || s_comm_policy == policy) return;
    s_comm_policy = policy;
    g_params_dirty = 1;
}

uint16_t params_comm_timeout_ms(void) { return s_comm_timeout_ms; }

void params_set_comm_timeout_ms(uint16_t ms)
{
    if (ms < 100U || s_comm_timeout_ms == ms) return;
    s_comm_timeout_ms = ms;
    g_params_dirty = 1;
}

void params_init(void)
{
    params_load();
    modbus_register_params(&s_hooks);

    /* 只把参数值写入 PWM 比较寄存器缓存，不启动 TIM4 通道；
     * 真正使能由模式/头初始化调用 pwm_start() 后按需 pwm_enable() */
    sync_outputs();
}
