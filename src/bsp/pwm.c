/**
 * @file  pwm.c
 * @brief TIM4 PWM 底层驱动：启动、占空比/频率设置、安全停止
 */
#include "pwm.h"
#include "tim.h"

#define PWM_DUTY_MAX   1000U
#define PWM_HZ_MIN     1U
#define PWM_HZ_MAX     20000U

static uint8_t  s_enabled;      /* 运行状态唯一来源；pwm_is_on() 只读这个 */
static uint16_t s_duty[2];      /* 两通道占空比缓存（‰），改频率后据此重算 CCR */
static uint32_t s_arr = 999U;   /* 当前 ARR，与 htim4 保持一致 */

/* TIM4 挂在 APB1 定时器时钟：APB1 分频不为 1 时定时器时钟 = PCLK1 × 2 */
static uint32_t pwm_timer_clock(void)
{
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();

    if ((RCC->CFGR & RCC_CFGR_PPRE1) == RCC_CFGR_PPRE1_DIV1) return pclk1;
    return pclk1 * 2U;
}

/* 按当前 ARR 把占空比写入指定通道 CCR */
static void pwm_apply_duty(uint8_t ch)
{
    uint32_t pulse = (uint32_t)s_duty[ch] * s_arr / PWM_DUTY_MAX;
    if (ch == PWM_MAIN) __HAL_TIM_SET_COMPARE(&htim4, TIM_CHANNEL_1, pulse);
    else                __HAL_TIM_SET_COMPARE(&htim4, TIM_CHANNEL_2, pulse);
}

/* 两通道 CCR 写 0，并关闭 PWM 输出（不改变占空比缓存时由调用方决定是否清零） */
static void pwm_channels_off(void)
{
    HAL_TIM_PWM_Stop(&htim4, TIM_CHANNEL_1);
    HAL_TIM_PWM_Stop(&htim4, TIM_CHANNEL_2);
    __HAL_TIM_SET_COMPARE(&htim4, TIM_CHANNEL_1, 0);
    __HAL_TIM_SET_COMPARE(&htim4, TIM_CHANNEL_2, 0);
}

void pwm_start(void)
{
    /* 初始化：确保定时器通道处于关闭状态，等 pwm_enable(1) 才真输出波形；
     * 原实现在此处 HAL_TIM_PWM_Start 后紧接着 sync_pwm 会导致上电即输出，已修正 */
    s_enabled = 0;
    s_duty[0] = 0;
    s_duty[1] = 0;
    s_arr = htim4.Instance->ARR;
    pwm_channels_off();
}

void pwm_enable(uint8_t enable)
{
    if (enable)
    {
        /* 先按缓存占空比恢复 CCR，再打开两通道输出 */
        pwm_apply_duty(0);
        pwm_apply_duty(1);
        HAL_TIM_PWM_Start(&htim4, TIM_CHANNEL_1);
        HAL_TIM_PWM_Start(&htim4, TIM_CHANNEL_2);
        s_enabled = 1;
    }
    else
    {
        pwm_channels_off();
        s_enabled = 0;
    }
}

uint8_t pwm_is_on(void) { return s_enabled; }

void pwm_set(pwm_ch_t ch, uint16_t duty)
{
    if (duty > PWM_DUTY_MAX) duty = PWM_DUTY_MAX;
    if (ch == PWM_MAIN)      s_duty[0] = duty;
    else if (ch == PWM_SUB)  s_duty[1] = duty;
    else return;

    pwm_apply_duty((uint8_t)ch);
}

void pwm_safe_stop(void)
{
    /* 急停/模式切换用：停通道、占空比清零、状态置停 */
    pwm_channels_off();
    s_duty[0] = 0;
    s_duty[1] = 0;
    s_enabled = 0;
}

void pwm_set_freq(uint32_t hz)
{
    if (hz < PWM_HZ_MIN) hz = PWM_HZ_MIN;
    if (hz > PWM_HZ_MAX) hz = PWM_HZ_MAX;

    uint32_t tclk = pwm_timer_clock();
    uint32_t psc  = (tclk + 999999U) / 1000000U; /* 先分到约 1 MHz 计数 */
    if (psc == 0) psc = 1;

    uint32_t arr = (tclk / psc) / hz;
    if (arr > 65536U)
    {
        /* 低频时加大分频，保证 ARR 不超过 16 位 */
        psc = tclk / (hz * 65536U) + 1U;
        arr = (tclk / psc) / hz;
    }
    if (arr > 65536U) arr = 65536U;
    if (arr < 2U)     arr = 2U;

    /* ARR 预装载 + 更新事件生效，避免改周期时出现半个周期毛刺 */
    htim4.Instance->CR1 |= TIM_CR1_ARPE;
    __HAL_TIM_SET_PRESCALER(&htim4, psc - 1U);
    __HAL_TIM_SET_AUTORELOAD(&htim4, arr - 1U);
    htim4.Instance->EGR = TIM_EGR_UG;
    __HAL_TIM_CLEAR_FLAG(&htim4, TIM_FLAG_UPDATE);
    s_arr = arr - 1U;

    /* 按新 ARR 重算两通道 CCR */
    pwm_apply_duty(0);
    pwm_apply_duty(1);
}
