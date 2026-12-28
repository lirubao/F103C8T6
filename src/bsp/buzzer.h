/**
 * @file  buzzer.h
 * @brief 蜂鸣器（PA1，NPN 低边驱动：高电平 = 响）
 */
#ifndef __BUZZER_H
#define __BUZZER_H

#include "board.h"

/* on = 1 → PA1 高 → Q11 导通 → 蜂鸣器响；on = 0 → 静音 */
void buzzer_set(uint8_t on);

/* 上电蜂鸣器自检：先 2s 静音，再响 0.5s，最后静音（验证高电平有效） */
void buzzer_startup_test(void);

#endif /* __BUZZER_H */
