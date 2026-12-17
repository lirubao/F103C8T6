/**
 * @file  modbus.h
 * @brief Modbus RTU 从站（USART2 / RS-232，115200-8-N-1）
 *
 * 通信对象：威纶通 HMI 作为 Modbus 主站，本机为从站。
 * 注意：Modbus 运行期间禁止调用 uart_puts/printf，否则会插入字节破坏报文帧。
 */
#ifndef __MODBUS_H
#define __MODBUS_H

#include "main.h"

/* 从站地址（1~247） */
#define MODBUS_SLAVE_ADDR 1U

/* 必须在 osKernelInitialize() 之后调用（启动接收中断 + 创建 Modbus 任务） */
void modbus_init(void);

#endif /* __MODBUS_H */
