/**
 * @file  board.c
 * @brief 板级输入读取（引脚初始化由 CubeMX 生成的 gpio.c 完成）
 */
#include "board.h"

uint8_t board_opto_get(void)
{
    uint8_t v = 0;

    /* 光耦集电极拉低 = 外部触点闭合，故读到 0 表示有效 */
    if (HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_13) == GPIO_PIN_RESET) v |= 0x01; /* SN1 */
    if (HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_14) == GPIO_PIN_RESET) v |= 0x02; /* SN2 */

    return v;
}
