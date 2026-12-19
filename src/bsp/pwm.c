/**
 * @file  pwm.c
 * @brief TIM4 PWM 底层驱动：启动、占空比设置
 *
 * 设计点：
 * 1. ARR 是 999（不是 1000），所以 Pulse = duty * 999 / 1000 才能让 1000‰ ≈ 满占空比
 * 2. CubeMX 已经把 TIM4 的 PSC/ARR/通道极性全配好，这里只启动和写 CCRx
 * 3. 只依赖 CubeMX 生成的 htim4 和 TIM4 句柄，零业务感知
 */
#include "pwm.h"
#include "tim.h"

#define PWM_ARR 999U /* 与 tim.c 里 htim4.Init.Period 保持一致 */

void pwm_start(void)
{
    /* 同时启动两个通道；HAL 内部会使能 TIM4 计数器，不会重复 */
    HAL_TIM_PWM_Start(&htim4, TIM_CHANNEL_1); /* 主振 PB6 */
    HAL_TIM_PWM_Start(&htim4, TIM_CHANNEL_2); /* 副振 PB7 */
}

void pwm_set(pwm_ch_t ch, uint16_t duty)
{
    if (duty > 1000) duty = 1000; /* 钳制 */

    uint32_t pulse = (uint32_t)duty * PWM_ARR / 1000U;

    switch (ch)
    {
    case PWM_MAIN: __HAL_TIM_SET_COMPARE(&htim4, TIM_CHANNEL_1, pulse); break;
    case PWM_SUB:  __HAL_TIM_SET_COMPARE(&htim4, TIM_CHANNEL_2, pulse); break;
    default: break;
    }
}

void pwm_all_on(void)
{
    pwm_set(PWM_MAIN, 1000);
    pwm_set(PWM_SUB,  1000);
}

void pwm_all_off(void)
{
    pwm_set(PWM_MAIN, 0);
    pwm_set(PWM_SUB,  0);
}
