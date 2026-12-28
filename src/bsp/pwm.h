/**
 * @file  pwm.h
 * @brief TIM4 PWM 驱动 —— 主振(PB6/CH1) 与 副振(PB7/CH2)
 *
 * 说明：
 *   1. TIM4 CH1/CH2 共用同一 ARR，因此主振与副振只能同频，占空比可独立设置。
 *   2. pwm_start() 只初始化并确保输出关闭，真正输出需调用 pwm_enable(1)。
 *   3. 占空比接口用千分比 (‰)，范围 0~1000。
 */
#ifndef __PWM_H
#define __PWM_H

#include <stdint.h>

/* 通道标识 —— 与 CubeMX 的 TIM_CHANNEL_1/2 一一对应 */
typedef enum
{
    PWM_MAIN = 0, /* PB6 / TIM4_CH1 —— 主振 */
    PWM_SUB  = 1, /* PB7 / TIM4_CH2 —— 副振 */
} pwm_ch_t;

/* 初始化两个通道并保持输出关闭（必须在 MX_TIM4_Init() 之后调用） */
void pwm_start(void);

/* 总闸：enable=1 开输出，enable=0 停输出（定时器通道关闭） */
void pwm_enable(uint8_t enable);
uint8_t pwm_is_on(void);

/* 设置占空比，duty 取值 0~1000 (‰)；超出自动钳制 */
void pwm_set(pwm_ch_t ch, uint16_t duty);

/* 设置 TIM4 频率（Hz，主/副振共用）；范围 1~20000 Hz，内部钳制 */
void pwm_set_freq(uint32_t hz);

/* 安全停止：关闭通道、占空比清零、记录状态为停 */
void pwm_safe_stop(void);

#endif /* __PWM_H */
