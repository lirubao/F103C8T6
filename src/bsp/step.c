/**
 * @file  step.c
 * @brief 步进脉冲生成：阻塞式方波，周期由 pps 决定
 */
#include "cmsis_os.h"
#include "board.h"
#include "step.h"

void step_init(void) {
    /* 默认电平拉低，驱动器不会误动作 */
    HAL_GPIO_WritePin(BOARD_STEPPER_PORT,
                      BOARD_STEP1_STEP_PIN | BOARD_STEP2_STEP_PIN, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(BOARD_STEPPER_PORT,
                      BOARD_STEP1_DIR_PIN | BOARD_STEP2_DIR_PIN, GPIO_PIN_RESET);
}

void step_stop_all(void) {
    /* STEP 为 NPN 开集驱动：MCU 低 = 输出关断，安全停止时全部拉低 */
    HAL_GPIO_WritePin(BOARD_STEPPER_PORT,
                      BOARD_STEP1_STEP_PIN | BOARD_STEP1_DIR_PIN | BOARD_STEP2_STEP_PIN | BOARD_STEP2_DIR_PIN,
                      GPIO_PIN_RESET);
}

void step_move(step_ch_t ch, uint8_t dir, uint16_t pulses, uint16_t pps) {
    uint16_t step_pin;
    uint16_t dir_pin;

    switch (ch) {
    case STEP_CH1:
        step_pin = BOARD_STEP1_STEP_PIN;
        dir_pin = BOARD_STEP1_DIR_PIN;
        break;
    case STEP_CH2:
        step_pin = BOARD_STEP2_STEP_PIN;
        dir_pin = BOARD_STEP2_DIR_PIN;
        break;
    default: return;
    }

    /* 速度换算：pps 上限 1000（osDelay 最小 1 ms），过低则按 1 脉冲/秒处理 */
    if (pps == 0) return;
    if (pps > 1000) pps = 1000;

    HAL_GPIO_WritePin(BOARD_STEPPER_PORT, dir_pin, dir ? GPIO_PIN_SET : GPIO_PIN_RESET);

    const uint32_t half_ms = (1000U / pps) / 2U; /* 半周期 */
    const uint32_t high_ms = (half_ms > 0) ? half_ms : 1;
    const uint32_t low_ms = (1000U / pps > 1) ? (1000U / pps - high_ms) : 1;

    for (uint16_t i = 0; i < pulses; i++) {
        HAL_GPIO_WritePin(BOARD_STEPPER_PORT, step_pin, GPIO_PIN_SET);
        osDelay(high_ms);
        HAL_GPIO_WritePin(BOARD_STEPPER_PORT, step_pin, GPIO_PIN_RESET);
        osDelay(low_ms);
    }
}
