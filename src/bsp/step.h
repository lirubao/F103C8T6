/**
 * @file  step.h
 * @brief 步进送料驱动（STEP/DIR，NPN 开集输出）
 *
 * 通道：J12 = 步进 1（PB0 STEP / PB1 DIR）
 *       J11 = 步进 2（PB10 STEP / PB11 DIR）
 * 说明书「步进模式」下用于加料，速度由 step_speed 参数决定。
 *
 * 注意：step_move() 内部用 osDelay 产生脉冲，只能在任务上下文调用，
 *       上限约 1 kHz（再高需要改用定时器 PWM/中断）。
 */
#ifndef __STEP_H
#define __STEP_H

#include <stdint.h>

typedef enum {
    STEP_CH1 = 0, /* J12 */
    STEP_CH2 = 1, /* J11 */
} step_ch_t;

void step_init(void);

/* 相对运动：dir 0/1 选择方向，pulses 脉冲数，pps 脉冲频率上限 1000 */
void step_move(step_ch_t ch, uint8_t dir, uint16_t pulses, uint16_t pps);

/* 两路 STEP/DIR 全部拉低（安全关断用）；使用硬件脉冲前需先停止定时器 */
void step_stop_all(void);

#endif /* __STEP_H */
