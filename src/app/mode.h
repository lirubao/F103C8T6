/**
 * @file  mode.h
 * @brief 双工艺模式管理：device_type 存储、扩展 Modbus 寄存器与命令分发
 *
 * 第 3 阶段先完成协议层扩展（公共/命令/多头/螺旋/配方寄存器与握手）；
 * 模式 0 暂由 head.c 单头状态机承接，模式 1 状态机在后续阶段实现。
 */
#ifndef __MODE_H
#define __MODE_H

#include <stdint.h>

void mode_init(void);          /* 初始化模式数据与扩展寄存器钩子（params_init 后调用） */
uint16_t mode_device_type(void); /* 当前生效的 device_type：0=多头 1=螺旋 */

#endif /* __MODE_H */
