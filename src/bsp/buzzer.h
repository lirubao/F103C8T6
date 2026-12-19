/**
 * @file  buzzer.h
 * @brief 蜂鸣器（PA1，NPN 低边驱动：高电平 = 响）
 */
#ifndef __BUZZER_H
#define __BUZZER_H

#include "board.h"

/* on = 1 → PA1 高 → Q11 导通 → 蜂鸣器响；on = 0 → 静音 */
void buzzer_set(uint8_t on);

#endif /* __BUZZER_H */
