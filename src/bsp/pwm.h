/**
 * @file  pwm.h
 * @brief TIM4 PWM 驱动 —— 主振(PB6/CH1) 与 副振(PB7/CH2)
 *
 * 物理参数由 CubeMX 固定：
 *   TIM4 时钟 0.5 MHz (APB1=36M / PSC=72)，ARR=999 → 周期 2 ms = 500 Hz
 *   CH1 PB6、CH2 PB7，PWM1、高极性
 *
 * 占空比接口用 **千分比 (‰)**，范围 0~1000，与 app/params 的 pwm_main/pwm_sub 对齐。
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

/* 启动两个 PWM 通道（必须在 MX_TIM4_Init() 之后调用） */
void pwm_start(void);

/* 总闸：enable=1 开输出，enable=0 停输出（定时器停止计数）
 * 占空比设置独立，停再开会恢复上次设置的值 */
void pwm_enable(uint8_t enable);
uint8_t pwm_is_on(void);

/* 设置占空比，duty 取值 0~1000 (‰)；超出自动钳制 */
void pwm_set(pwm_ch_t ch, uint16_t duty);

/* 一键全开 / 全关，等价于 pwm_set(ch, 1000/0) 但更语义化 */
void pwm_all_on(void);
void pwm_all_off(void);

#endif /* __PWM_H */
