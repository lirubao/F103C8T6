/**
 * @file  board.c
 * @brief 板级输入读取（引脚初始化由 CubeMX 生成的 gpio.c 完成）
 */
#include "board.h"
#include "opto.h"

void board_early_init(void) {
    /* PA15/PB3/PB4 复位后为 JTAG 脚：必须 AFIO_MAPR.SWJ_CFG=010（关 JTAG 留 SWD）
     * 后才能当普通 GPIO；HAL_MspInit 已做过一次，这里幂等再确认一次 */
    __HAL_RCC_AFIO_CLK_ENABLE();
    __HAL_AFIO_REMAP_SWJ_NOJTAG();
}

uint8_t board_opto_get(void) {
    uint8_t v = 0;

    /* 光耦集电极拉低 = 外部触点闭合，故读到 0 表示有效 */
    if (HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_13) == GPIO_PIN_RESET) v |= 0x01; /* SN1 */
    if (HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_14) == GPIO_PIN_RESET) v |= 0x02; /* SN2 */

    return v;
}

uint8_t board_opto_get_debounced(void) {
    /* 复用 opto 的 80 ms 移位消抖结果，供 Modbus 离散输入与状态机判断用 */
    return (uint8_t)((opto_get(0) ? 0x01 : 0) | (opto_get(1) ? 0x02 : 0));
}
