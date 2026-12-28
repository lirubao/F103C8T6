/**
 * @file  uart.h
 * @brief USART2（RS-232，PA2=TX / PA3=RX）发送、串口参数配置与 printf 重定向
 *
 * 串口参数约定（对应提示词）：
 *   默认 9600 8N1，支持 115200 8N1 / 8E1；
 *   8E1 时 STM32 需配置 WordLength=9B + Parity=EVEN（9 位包含校验位）。
 *
 * 注意：UART_CFG_DEFAULT 当前保持 115200 8N1，以兼容现有威纶通 HMI 工程；
 * 确认 HMI 侧同步修改后，把下面宏改为 UART_CFG_9600_8N1 即可。
 */
#ifndef __UART_H
#define __UART_H

#include "main.h"

/* 串口配置编码（后续写入参数区 0x002D 时按此枚举转换） */
#define UART_CFG_9600_8N1   0U /* 9600 8N1（提示词默认） */
#define UART_CFG_115200_8N1 1U /* 115200 8N1（现场 HMI 当前使用） */
#define UART_CFG_115200_8E1 2U /* 115200 8E1（偶校验，9 位字长） */
#define UART_CFG_DEFAULT    UART_CFG_115200_8N1

void uart_write(const uint8_t *data, uint16_t len); /* 阻塞发送 */
void uart_puts(const char *str);

/* 按配置编码填充 UART 句柄的波特率/字长/校验字段（不启动外设） */
void uart_fill_cfg(UART_HandleTypeDef *h, uint8_t cfg);

/* 运行期切换串口参数：需在 Modbus 停止/停机态调用；返回 0=成功 */
uint8_t uart_apply_config(uint8_t cfg);

#endif /* __UART_H */
