/**
 * @file  tim_step.h
 * @brief 硬件定时器步进脉冲发生器（TIM2/TIM3，1~10000 Hz，可计数）
 *
 * 引脚映射（与板级一致）：
 *   通道 1：PB0 = TIM3_CH3 STEP、PB1 = DIR
 *   通道 2：PB10 = TIM2_CH3 STEP（TIM2 部分重映射 10）、PB11 = DIR
 *
 * 使用场景：螺旋模式三段脉冲送料（1~10000 Hz）。多头点动仍可用 step_move()。
 * 停止时会把 STEP 引脚切回普通推挽输出低电平，避免驱动器误动作。
 */
#ifndef __TIM_STEP_H
#define __TIM_STEP_H

#include <stdint.h>
#include "step.h"

/**
 * @brief 启动脉冲串
 * @param ch      STEP_CH1 / STEP_CH2
 * @param dir     方向（0/1，与 step_move 一致）
 * @param pps     脉冲频率 1~10000 Hz，越界自动钳制
 * @param pulses  脉冲数；0 表示连续输出直到 tim_step_stop
 */
void tim_step_start(step_ch_t ch, uint8_t dir, uint16_t pps, uint32_t pulses);

/** 停止指定通道（STEP 脚回低电平） */
void tim_step_stop(step_ch_t ch);

/** 停止全部通道（安全关断用） */
void tim_step_stop_all(void);

/** 是否有通道正在输出脉冲 */
uint8_t tim_step_any_active(void);

/** 指定通道是否正在输出 */
uint8_t tim_step_is_active(step_ch_t ch);

/** 指定通道是否已按脉冲数正常完成（启动后到停止前为 0） */
uint8_t tim_step_is_done(step_ch_t ch);

/** 本次启动后已输出的脉冲数 */
uint32_t tim_step_pulse_count(step_ch_t ch);

#endif /* __TIM_STEP_H */
