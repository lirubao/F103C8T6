/**
 * @file  uart.h
 * @brief USART2（RS-232，PA2=TX / PA3=RX）发送与 printf 重定向
 *
 * USART2 的引脚与 115200-8-N-1 参数由 CubeMX 生成的 Core/Src/usart.c 初始化
 * （MX_USART2_UART_Init），本文件只保留业务侧使用的发送接口。
 */
#ifndef __UART_H
#define __UART_H

#include "main.h"

void uart_write(const uint8_t *data, uint16_t len); /* 阻塞发送 */
void uart_puts(const char *str);

#endif /* __UART_H */
