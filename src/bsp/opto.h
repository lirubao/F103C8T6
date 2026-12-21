#ifndef OPTO_H
#define OPTO_H

#include <stdint.h>

/**
 * @brief 光耦输入（低有效）
 *   SN1 = PC13（J2.3）  SN2 = PC14（J1.3）
 *
 * PC13/PC14/PC15 属备份域，本工程禁用 LSE/RTC，只当普通 GPIO 用（内部上拉）。
 */
void opto_init(void);

/**
 * @brief 采样并消抖，建议 10ms 周期调用
 *   每位用 8 位移位寄存器：连续 8 次全 1 才置位，全 0 才复位（约 80ms 消抖）
 */
void opto_poll(void);

/**
 * @brief 取消抖后的电平
 * @param idx 0 = SN1，1 = SN2
 * @return 1 = 有信号，0 = 无信号
 */
uint8_t opto_get(uint8_t idx);

#endif /* OPTO_H */
