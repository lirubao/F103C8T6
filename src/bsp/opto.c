#include "opto.h"
#include "stm32f1xx_hal.h"

#define OPTO_NUM 2
#define OPTO_PORT GPIOC
#define OPTO_PIN_1 GPIO_PIN_13 /* SN1 */
#define OPTO_PIN_2 GPIO_PIN_14 /* SN2 */

static uint8_t s_shift[OPTO_NUM]; /* 移位消抖寄存器 */
static uint8_t s_state[OPTO_NUM]; /* 稳定后的电平 */

void opto_init(void) {
    GPIO_InitTypeDef g = {0};

    __HAL_RCC_GPIOC_CLK_ENABLE();

    g.Pin = (uint16_t)(OPTO_PIN_1 | OPTO_PIN_2);
    g.Mode = GPIO_MODE_INPUT;
    g.Pull = GPIO_PULLUP;
    g.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(OPTO_PORT, &g);

    s_shift[0] = s_shift[1] = 0;
    s_state[0] = s_state[1] = 0;
}

void opto_poll(void) {
    const uint16_t pins[OPTO_NUM] = {OPTO_PIN_1, OPTO_PIN_2};

    for (uint8_t i = 0; i < OPTO_NUM; i++) {
        /* 光耦导通时把引脚拉低，取反成“有信号” */
        uint8_t v = (HAL_GPIO_ReadPin(OPTO_PORT, pins[i]) == GPIO_PIN_RESET) ? 1U : 0U;

        s_shift[i] = (uint8_t)((s_shift[i] << 1) | v);
        if (s_shift[i] == 0xFF)
            s_state[i] = 1; /* 连续 8 次有信号 */
        else if (s_shift[i] == 0x00)
            s_state[i] = 0; /* 连续 8 次无信号 */
    }
}

uint8_t opto_get(uint8_t idx) {
    return (idx < OPTO_NUM) ? s_state[idx] : 0;
}
