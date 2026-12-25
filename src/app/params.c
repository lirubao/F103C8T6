/**
 * @file  params.c
 * @brief 工艺参数的默认值、量程钳制与 Flash 掉电保存
 */
#include <string.h>
#include <stddef.h>
#include "stm32f1xx_hal.h"
#include "crc16.h"
#include "modbus.h"
#include "pwm.h"
#include "params.h"

#define PARAMS_FLASH_ADDR 0x0800FC00U /* 64 KB 芯片的最后一页（1 KB）*/
#define PARAMS_MAGIC      0x50415241U /* "PARA" */

/* Flash 中的落盘布局：magic + 参数 + 称重校准 + CRC，长度为偶数，满足半字编程 */
typedef struct
{
    uint32_t    magic;
    params_t    param;
    weigh_cal_t cal;
    uint16_t    crc;
} params_flash_t;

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

static weigh_cal_t s_cal; /* 称重校准运行副本，随参数一同落盘 */

const weigh_cal_t *params_cal_get(void) { return &s_cal; }

void params_cal_update(const weigh_cal_t *cal)
{
    if (!cal) return;
    s_cal = *cal;
    (void)params_save();
}

/* 参数寄存器地址（与 params_t 字段顺序严格一致）*/
#define REG_PWM_MAIN  4
#define REG_PWM_SUB   7

/* 参数变更后，钳制 + 同步 PWM 占空比（app → bsp 单向，合法）*/
static void sync_pwm(void)
{
    params_clamp();
    pwm_set(PWM_MAIN, g_params.pwm_main);
    pwm_set(PWM_SUB,  g_params.pwm_sub);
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
}

void params_restore_default(void)
{
    g_params = s_default;
    g_params_dirty = 1;
    sync_pwm(); /* 默认值立即生效 */
}

void params_load(void)
{
    const params_flash_t *flash = (const params_flash_t *)PARAMS_FLASH_ADDR;

    /* CRC 覆盖 magic + 参数 + 校准（到 crc 字段之前），避免空片（0xFF）被误判为有效 */
    if (flash->magic == PARAMS_MAGIC &&
        flash->crc == crc16_modbus((const uint8_t *)flash,
                                   (uint16_t)offsetof(params_flash_t, crc)))
    {
        g_params = flash->param;
        s_cal    = flash->cal;
        g_params_dirty = 0;
    }
    else
    {
        g_params = s_default; /* 首次上电或数据损坏：用默认值，待 HMI 下发后再保存 */
        s_cal    = (weigh_cal_t){0}; /* magic=0 → 未标定，head 走时长降级 */
        g_params_dirty = 0;
    }
    params_clamp();
}

uint8_t params_save(void)
{
    params_flash_t image = {0}; /* 结构体填充字节清零，保证 CRC 覆盖内容确定 */
    FLASH_EraseInitTypeDef erase = {0};
    uint32_t page_error = 0;

    image.magic = PARAMS_MAGIC;
    image.param = g_params;
    image.cal   = s_cal;
    /* 只算到 crc 字段之前，否则会把未定的 crc 字段本身算进去导致加载校验必然失败 */
    image.crc   = crc16_modbus((const uint8_t *)&image,
                               (uint16_t)offsetof(params_flash_t, crc));

    /* 注意：擦除整页，期间 CPU 取指会暂停约 20~40 ms，属正常现象 */
    HAL_FLASH_Unlock();

    erase.TypeErase   = FLASH_TYPEERASE_PAGES;
    erase.PageAddress = PARAMS_FLASH_ADDR;
    erase.NbPages     = 1;
    if (HAL_FLASHEx_Erase(&erase, &page_error) != HAL_OK)
    {
        HAL_FLASH_Lock();
        return 1;
    }

    const uint16_t *src = (const uint16_t *)&image;
    for (uint32_t i = 0; i < sizeof(params_flash_t) / 2U; i++)
    {
        if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD,
                              PARAMS_FLASH_ADDR + i * 2U, src[i]) != HAL_OK)
        {
            HAL_FLASH_Lock();
            return 1;
        }
    }

    HAL_FLASH_Lock();
    g_params_dirty = 0;
    return 0;
}

/* ═══════════════════════════════════════════════════════════════════
 * modbus 协议层钩子：让 mid/modbus 不直接依赖 app/params 的任何符号
 * 字段顺序严格对齐 Modbus 参数区 0~6
 * ═══════════════════════════════════════════════════════════════════ */

static uint8_t  hk_is_dirty(void)            { return g_params_dirty; }
static uint8_t  hk_do_save(void)             { return params_save(); }
static void     hk_restore_default(void)     { params_restore_default(); }

static uint16_t hk_param_read(uint16_t addr)
{
    /* params_t 全为 uint16 无填充，字段顺序与寄存器 0~12 一致 */
    if (addr >= PARAM_REG_NUM) return 0;
    return ((uint16_t *)&g_params)[addr];
}

static uint8_t hk_param_write(uint16_t addr, uint16_t val)
{
    if (addr >= PARAM_REG_NUM) return 1;
    ((uint16_t *)&g_params)[addr] = val;
    g_params_dirty = 1;
    params_clamp(); /* 所有字段可能越界：pwm 1000、时间 5000 等 */

    /* PWM 变更同步到 bsp（clamp 之后，用钳制后的值）*/
    if (addr == REG_PWM_MAIN) pwm_set(PWM_MAIN, g_params.pwm_main);
    if (addr == REG_PWM_SUB)  pwm_set(PWM_SUB,  g_params.pwm_sub);
    return 0;
}

static const mb_params_hooks_t s_hooks = {
    .is_dirty           = hk_is_dirty,
    .do_save            = hk_do_save,
    .do_restore_default = hk_restore_default,
    .param_read         = hk_param_read,
    .param_write        = hk_param_write,
};

void params_init(void)
{
    params_load();
    modbus_register_params(&s_hooks);

    /* 启动 TIM4 PWM 并应用初始占空比（默认 50% + 30%）*/
    pwm_start();
    sync_pwm();
}
