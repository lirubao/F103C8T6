/**
 * @file  tim_step.c
 * @brief TIM2/TIM3 硬件步进脉冲实现
 *
 * 计数方式：PWM 输出方波，每次更新中断计 1 个脉冲，达到目标脉冲数后
 * 在中断内关闭通道并把 STEP 引脚切回 GPIO 低电平。
 * 注意：TIM2 使用部分重映射 10（CH3/CH4 → PB10/PB11），不影响 PA15/PB3 拨码。
 */
#include "tim_step.h"
#include "stm32f1xx_hal.h"

#define TS_MAX_PPS        10000U
#define TS_PULSE_CONT     0xFFFFFFFFU /* pulses=0 时的连续计数标记 */

typedef struct
{
    TIM_TypeDef        *inst;
    TIM_HandleTypeDef   htim;
    uint32_t            irqn;
    uint16_t            step_pin;
    uint16_t            dir_pin;
    uint8_t             inited;
    uint8_t             active;
    uint8_t             finished;
    uint32_t            remain;      /* 剩余脉冲数（TS_PULSE_CONT 表示连续） */
    uint32_t            pulse_cnt;   /* 已输出脉冲数 */
} ts_ctx_t;

/* 通道 0 = STEP_CH1（TIM3_CH3/PB0），通道 1 = STEP_CH2（TIM2_CH3/PB10） */
static ts_ctx_t s_ctx[2] = {
    { .inst = TIM3, .irqn = TIM3_IRQn, .step_pin = GPIO_PIN_0,  .dir_pin = GPIO_PIN_1  },
    { .inst = TIM2, .irqn = TIM2_IRQn, .step_pin = GPIO_PIN_10, .dir_pin = GPIO_PIN_11 },
};

/* APB1 定时器时钟：APB1 分频非 1 时为 PCLK1 × 2 */
static uint32_t ts_timer_clock(void)
{
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();

    if ((RCC->CFGR & RCC_CFGR_PPRE1) == RCC_CFGR_PPRE1_DIV1) return pclk1;
    return pclk1 * 2U;
}

/* STEP 引脚切回普通推挽输出并拉低（确保驱动器不动作） */
static void ts_pin_gpio_low(uint8_t idx)
{
    GPIO_InitTypeDef g = {0};

    g.Pin   = s_ctx[idx].step_pin;
    g.Mode  = GPIO_MODE_OUTPUT_PP;
    g.Pull  = GPIO_NOPULL;
    g.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOB, &g);
    HAL_GPIO_WritePin(GPIOB, s_ctx[idx].step_pin, GPIO_PIN_RESET);
}

/* STEP 引脚切到定时器复用推挽输出（高速保证 10 kHz 边沿） */
static void ts_pin_af(uint8_t idx)
{
    GPIO_InitTypeDef g = {0};

    g.Pin   = s_ctx[idx].step_pin;
    g.Mode  = GPIO_MODE_AF_PP;
    g.Pull  = GPIO_NOPULL;
    g.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOB, &g);
}

/* 惰性初始化：仅首次使用某通道时配置定时器、GPIO 与中断 */
static void ts_ensure_init(uint8_t idx)
{
    ts_ctx_t *c = &s_ctx[idx];
    TIM_OC_InitTypeDef oc = {0};

    if (c->inited) return;

    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_AFIO_CLK_ENABLE();

    if (idx == 0)
    {
        __HAL_RCC_TIM3_CLK_ENABLE(); /* TIM3 无重映射：CH3/CH4 即 PB0/PB1 */
    }
    else
    {
        __HAL_RCC_TIM2_CLK_ENABLE();
        __HAL_AFIO_REMAP_TIM2_PARTIAL_2(); /* TIM2_REMAP=10：CH3/CH4 → PB10/PB11 */
    }

    c->htim.Instance               = c->inst;
    c->htim.Init.Prescaler         = 71; /* 先占位，启动时按频率重算 */
    c->htim.Init.CounterMode       = TIM_COUNTERMODE_UP;
    c->htim.Init.Period            = 999;
    c->htim.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    c->htim.Init.RepetitionCounter = 0;
    c->htim.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
    HAL_TIM_PWM_Init(&c->htim);

    oc.OCMode     = TIM_OCMODE_PWM1;
    oc.Pulse      = 0;
    oc.OCPolarity = TIM_OCPOLARITY_HIGH;
    oc.OCFastMode = TIM_OCFAST_DISABLE;
    HAL_TIM_PWM_ConfigChannel(&c->htim, &oc, TIM_CHANNEL_3);

    ts_pin_gpio_low(idx); /* 初始保持低电平 */

    /* 中断优先级 6：不调用 FreeRTOS API，数值 >=5 避免破坏临界区 */
    HAL_NVIC_SetPriority(c->irqn, 6, 0);
    HAL_NVIC_EnableIRQ(c->irqn);

    c->inited = 1;
}

/* 硬件停止：先关输出再切 GPIO，避免切换过程产生毛刺 */
static void ts_hw_stop(uint8_t idx, uint8_t finished)
{
    ts_ctx_t *c = &s_ctx[idx];

    if (!c->inited) return;

    __HAL_TIM_DISABLE_IT(&c->htim, TIM_IT_UPDATE);
    c->inst->CCER &= (uint16_t)~(TIM_CCER_CC3E);
    __HAL_TIM_DISABLE(&c->htim);
    __HAL_TIM_SET_COMPARE(&c->htim, TIM_CHANNEL_3, 0);
    __HAL_TIM_SET_COUNTER(&c->htim, 0);
    /* 同步 HAL 通道状态机回 READY，否则下次 HAL_TIM_PWM_Start 会因 BUSY 被拒绝 */
    HAL_TIM_PWM_Stop(&c->htim, TIM_CHANNEL_3);

    ts_pin_gpio_low(idx);

    c->active   = 0;
    c->finished = finished;
}

void tim_step_start(step_ch_t ch, uint8_t dir, uint16_t pps, uint32_t pulses)
{
    if (ch != STEP_CH1 && ch != STEP_CH2) return;

    uint8_t idx = (uint8_t)ch;
    ts_ctx_t *c = &s_ctx[idx];

    if (pps == 0) return;
    if (pps > TS_MAX_PPS) pps = (uint16_t)TS_MAX_PPS;

    ts_ensure_init(idx);
    if (c->active) ts_hw_stop(idx, 0); /* 重复启动：先停当前脉冲串 */

    /* 方向脚：与 step_move 相同电平语义 */
    HAL_GPIO_WritePin(GPIOB, c->dir_pin, dir ? GPIO_PIN_SET : GPIO_PIN_RESET);

    /* 计算 PSC/ARR：优先 1 MHz 计数；低频时加大 PSC，保证 ARR 为 16 位 */
    uint32_t tclk = ts_timer_clock();
    uint32_t psc  = (tclk + 999999U) / 1000000U;
    if (psc == 0) psc = 1;
    uint32_t arr = (tclk / psc) / pps;
    if (arr > 65536U)
    {
        psc = tclk / ((uint32_t)pps * 65536U) + 1U;
        arr = (tclk / psc) / pps;
    }
    if (arr > 65536U) arr = 65536U;
    if (arr < 2U)     arr = 2U;

    __HAL_TIM_SET_PRESCALER(&c->htim, psc - 1U);
    __HAL_TIM_SET_AUTORELOAD(&c->htim, arr - 1U);
    __HAL_TIM_SET_COMPARE(&c->htim, TIM_CHANNEL_3, (arr * 1U) / 2U); /* 约 50% 占空 */
    __HAL_TIM_SET_COUNTER(&c->htim, 0);
    c->inst->EGR = TIM_EGR_UG;
    __HAL_TIM_CLEAR_FLAG(&c->htim, TIM_FLAG_UPDATE);

    c->remain    = (pulses == 0) ? TS_PULSE_CONT : pulses;
    c->pulse_cnt = 0;
    c->active    = 1;
    c->finished  = 0;

    ts_pin_af(idx);
    __HAL_TIM_ENABLE_IT(&c->htim, TIM_IT_UPDATE);
    HAL_TIM_PWM_Start(&c->htim, TIM_CHANNEL_3);
}

void tim_step_stop(step_ch_t ch)
{
    if (ch != STEP_CH1 && ch != STEP_CH2) return;
    ts_hw_stop((uint8_t)ch, 0);
}

void tim_step_stop_all(void)
{
    ts_hw_stop(0, 1);
    ts_hw_stop(1, 1);
}

uint8_t tim_step_any_active(void)
{
    return (uint8_t)((s_ctx[0].active || s_ctx[1].active) ? 1 : 0);
}

uint8_t tim_step_is_active(step_ch_t ch)
{
    return (ch <= STEP_CH2) ? s_ctx[ch].active : 0;
}

uint8_t tim_step_is_done(step_ch_t ch)
{
    if (ch > STEP_CH2) return 0;
    return (uint8_t)((!s_ctx[ch].active && s_ctx[ch].finished) ? 1 : 0);
}

uint32_t tim_step_pulse_count(step_ch_t ch)
{
    return (ch <= STEP_CH2) ? s_ctx[ch].pulse_cnt : 0;
}

/* 更新中断：每来一个周期计 1 脉冲，剩余为 0 时停止并标记完成 */
static void ts_irq_handler(uint8_t idx)
{
    ts_ctx_t *c = &s_ctx[idx];

    if ((__HAL_TIM_GET_FLAG(&c->htim, TIM_FLAG_UPDATE) == RESET) ||
        (__HAL_TIM_GET_IT_SOURCE(&c->htim, TIM_IT_UPDATE) == RESET)) return;

    __HAL_TIM_CLEAR_FLAG(&c->htim, TIM_FLAG_UPDATE);

    if (!c->active) return;

    c->pulse_cnt++;
    if (c->remain != TS_PULSE_CONT)
    {
        if (c->remain > 0) c->remain--;
        if (c->remain == 0) ts_hw_stop(idx, 1); /* 达到目标脉冲数：停脉冲 */
    }
}

/* 定时器中断入口（工程中未在其他文件定义，避免重复） */
void TIM3_IRQHandler(void)
{
    ts_irq_handler(0);
}

void TIM2_IRQHandler(void)
{
    ts_irq_handler(1);
}
