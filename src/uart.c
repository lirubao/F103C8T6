/**
 * @file  uart.c
 * @brief USART2 发送封装 + printf 重定向（硬件初始化见 Core/Src/usart.c）
 */
#include <string.h>
#include "usart.h"
#include "uart.h"

void uart_write(const uint8_t *data, uint16_t len)
{
    /* 阻塞发送，1 s 超时远大于 115200 下逐字节所需时间，避免异常时永久挂起 */
    HAL_UART_Transmit(&huart2, (uint8_t *)data, len, 1000);
}

void uart_puts(const char *str)
{
    uart_write((const uint8_t *)str, (uint16_t)strlen(str));
}

/**
 * @brief 覆盖 syscalls.c 中的 __attribute__((weak)) _write，让 printf 输出到 USART2
 */
int _write(int file, char *ptr, int len)
{
    (void)file;
    uart_write((const uint8_t *)ptr, (uint16_t)len);
    return len;
}
