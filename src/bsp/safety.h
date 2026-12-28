/**
 * @file  safety.h
 * @brief 集中安全关断：门/执行器、PWM、步进、蜂鸣器、称重 CS# 回到安全态
 *
 * 用于上电初始化、停机、急停、报警、模式切换前，保证执行器无输出。
 * 注意：CAN 停收发由 CAN 应用层在模式切换时处理（第 4 阶段接入）。
 */
#ifndef __SAFETY_H
#define __SAFETY_H

#include <stdint.h>

/** 上电/初始化时强制一次安全电平 */
void safety_init(void);

/** 关断全部输出：可重复调用（幂等） */
void safety_off_all(void);

/** 检查软件输出状态是否均处于关闭（1=安全） */
uint8_t safety_is_safe(void);

#endif /* __SAFETY_H */
