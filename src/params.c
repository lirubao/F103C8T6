/**
 * @file  params.c
 * @brief 工艺参数的默认值、量程钳制与 Flash 掉电保存
 */
#include <string.h>
#include "stm32f1xx_hal.h"
#include "crc16.h"
#include "params.h"

#define PARAMS_FLASH_ADDR 0x0800FC00U /* 64 KB 芯片的最后一页（1 KB）*/
#define PARAMS_MAGIC      0x50415241U /* "PARA" */

/* Flash 中的落盘布局：magic + 参数 + CRC，长度 20 字节且为偶数，满足半字编程 */
typedef struct
{
    uint32_t magic;
    params_t param;
    uint16_t crc;
} params_flash_t;

/* 出厂默认值，后续按工艺调整 */
static const params_t s_default = {
    .target_weight = 500, /* 50.0 g */
    .tol_up        = 10,  /* +1.0 g */
    .tol_down      = 10,  /* -1.0 g */
    .pwm_main      = 500, /* 50% */
    .pwm_sub       = 300, /* 30% */
    .step_speed    = 500, /* 500 脉冲/s */
    .step_jog      = 100,
};

params_t g_params;
uint8_t  g_params_dirty;

void params_clamp(void)
{
    if (g_params.pwm_main > 1000) g_params.pwm_main = 1000;
    if (g_params.pwm_sub  > 1000) g_params.pwm_sub  = 1000;
    if (g_params.step_speed > 20000) g_params.step_speed = 20000;
    if (g_params.step_jog   > 10000) g_params.step_jog   = 10000;
}

void params_restore_default(void)
{
    g_params = s_default;
    g_params_dirty = 1;
}

void params_load(void)
{
    const params_flash_t *flash = (const params_flash_t *)PARAMS_FLASH_ADDR;

    /* CRC 覆盖 magic + 参数，避免空片（0xFF）被误判为有效 */
    if (flash->magic == PARAMS_MAGIC &&
        flash->crc == crc16_modbus((const uint8_t *)flash,
                                   (uint16_t)(sizeof(params_flash_t) - sizeof(uint16_t))))
    {
        g_params = flash->param;
        g_params_dirty = 0;
    }
    else
    {
        g_params = s_default; /* 首次上电或数据损坏：用默认值，待 HMI 下发后再保存 */
        g_params_dirty = 0;
    }
    params_clamp();
}

uint8_t params_save(void)
{
    params_flash_t image;
    FLASH_EraseInitTypeDef erase = {0};
    uint32_t page_error = 0;

    image.magic = PARAMS_MAGIC;
    image.param = g_params;
    image.crc   = crc16_modbus((const uint8_t *)&image,
                               (uint16_t)(sizeof(params_flash_t) - sizeof(uint16_t)));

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
