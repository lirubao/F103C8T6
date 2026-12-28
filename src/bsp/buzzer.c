/**
 * @file  buzzer.c
 * @brief 蜂鸣器控制（PA1 普通 GPIO 高/低电平驱动）
 *
 * 经 2026-12-18 实测确认：PA1 高电平 = 响、低电平 = 静音，对应 Q11(S8050 NPN)
 * 低边驱动（HNB09A05 为 5V 有源蜂鸣器，直流驱动即可发声）。
 */
#include "buzzer.h"

void buzzer_set(uint8_t on)
{
#if BOARD_BUZZER_ACTIVE_HIGH
    /* on=1 拉高 PA1 → Q11 导通 → 蜂鸣器响；on=0 拉低 → 静音 */
    HAL_GPIO_WritePin(BOARD_BUZZER_PORT, BOARD_BUZZER_PIN,
                      on ? GPIO_PIN_SET : GPIO_PIN_RESET);
#else
    /* 若硬件更改为低电平有效，将 board.h 的 BOARD_BUZZER_ACTIVE_HIGH 改为 0 */
    HAL_GPIO_WritePin(BOARD_BUZZER_PORT, BOARD_BUZZER_PIN,
                      on ? GPIO_PIN_RESET : GPIO_PIN_SET);
#endif
}

/* 上电自检：PA1 低 2s（静音）→ 高 0.5s（应响）→ 低（静音）；需在调度器启动前调用 */
void buzzer_startup_test(void)
{
    buzzer_set(0);
    HAL_Delay(2000);
    buzzer_set(1);
    HAL_Delay(500);
    buzzer_set(0);
}
