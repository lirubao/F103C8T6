/**
 * @file  uart.c
 * @brief USART2 发送封装 + printf 重定向（硬件初始化见 Core/Src/usart.c）
 */
#include <string.h>
#include "usart.h"
#include "uart.h"

void uart_fill_cfg(UART_HandleTypeDef *h, uint8_t cfg)
{
    /* 8E1 在 STM32 上用 9 位字长承载 8 数据位 + 1 校验位 */
    if (cfg == UART_CFG_115200_8E1)
    {
        h->Init.BaudRate   = 115200U;
        h->Init.WordLength = UART_WORDLENGTH_9B;
        h->Init.Parity     = UART_PARITY_EVEN;
    }
    else
    {
        h->Init.BaudRate   = (cfg == UART_CFG_9600_8N1) ? 9600U : 115200U;
        h->Init.WordLength = UART_WORDLENGTH_8B;
        h->Init.Parity     = UART_PARITY_NONE;
    }
}

uint8_t uart_apply_config(uint8_t cfg)
{
    /* 重新初始化外设：调用方必须先停止 Modbus 收发，避免中断中改动寄存器 */
    HAL_UART_DeInit(&huart2);
    uart_fill_cfg(&huart2, cfg);
    return (HAL_UART_Init(&huart2) == HAL_OK) ? 0U : 1U;
}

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
