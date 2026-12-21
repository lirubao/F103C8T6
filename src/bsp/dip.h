#ifndef DIP_H
#define DIP_H

#include <stdint.h>

/**
 * @brief 拨码开关 SW1（6 位，内部上拉，ON=接地=0，OFF=1）
 *
 * 位序（依据《板号调整说明(ON 为 0)》）：
 *   位1 PA15 = 主/从      位2 PB3  = 开/关
 *   位3 PB4  = 地址 bit3   位4 PB5  = 地址 bit2
 *   位5 PA12 = 地址 bit1   位6 PC15 = 地址 bit0
 *
 * 板号 = addr + 1（1~16）。PA15/PB3/PB4 复位后默认是 JTAG 脚，
 * 必须先把 AFIO_MAPR.SWJ_CFG 置 010（关 JTAG、保留 SWD）才能当 GPIO 用。
 */
void dip_init(void);

/**
 * @brief 重新采样并消抖，需 10ms 左右周期调用
 * @return 1 = 拨码状态发生变化，0 = 未变
 */
uint8_t dip_poll(void);

uint8_t dip_addr(void);      /**< 0~15 */
uint8_t dip_is_master(void); /**< 1 = 主机 */
uint8_t dip_enabled(void);   /**< 1 = 本板启用 */

#endif /* DIP_H */
