/**
 * @file  buzzer.c
 * @brief 蜂鸣器控制（PA1 高电平 = 响，见《引脚分布文档》§3.7）
 */
#include "buzzer.h"

void buzzer_set(uint8_t on)
{
    HAL_GPIO_WritePin(BOARD_BUZZER_PORT, BOARD_BUZZER_PIN,
                      on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}
