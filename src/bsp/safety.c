/**
 * @file  safety.c
 * @brief 集中安全关断实现：先断执行器输出，再确认状态
 */
#include "safety.h"
#include "buzzer.h"
#include "gate.h"
#include "pwm.h"
#include "step.h"
#include "tim_step.h"
#include "weigh.h"

void safety_off_all(void)
{
    /* 顺序固定：先停止动力输出，再停示警，避免切换瞬间误动作。
     * 注意：运行期不停称重 CS#（连续转换要求 CS 保持低），仅上电初始化阶段置高 */
    buzzer_set(0);       /* 蜂鸣器按极性置“关” */
    pwm_safe_stop();     /* TIM4 主/副振：停通道 + CCR=0 */
    tim_step_stop_all(); /* TIM2/TIM3 脉冲停 + STEP 脚拉低 */
    step_stop_all();     /* GPIO 步进/方向脚拉低兜底 */
    gate_all_off();      /* PA8~PA11 全部回关闭电平（默认高） */
}

void safety_init(void)
{
    safety_off_all();
    weigh_cs_idle(); /* 上电称重初始化前保持 CS# 空闲高，避免误选中 ADC */
}

uint8_t safety_is_safe(void)
{
    /* 软件可见状态检查：PWM 未输出、硬件脉冲停止、执行器全关 */
    if (pwm_is_on())           return 0;
    if (tim_step_any_active()) return 0;
    if (!gate_is_all_off())    return 0;
    return 1;
}
