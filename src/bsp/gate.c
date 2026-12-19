/**
 * @file  gate.c
 * @brief 门控实现：PNP 反相驱动，INA 低 + INB 高 = 动作
 */
#include "gate.h"
#include "board.h"

/* 单门输出：ina_pin 低、inb_pin 高 → TC118S 正转开门；两脚同高 → 关闭 */
static void gate_drive(uint16_t ina_pin, uint16_t inb_pin, uint8_t open)
{
    HAL_GPIO_WritePin(BOARD_GATE_PORT, ina_pin, open ? GPIO_PIN_RESET : GPIO_PIN_SET);
    HAL_GPIO_WritePin(BOARD_GATE_PORT, inb_pin, GPIO_PIN_SET);
}

void gate_init(void)
{
    gate_drive(BOARD_GATE_ZHEN_A, BOARD_GATE_ZHEN_B, 0);
    gate_drive(BOARD_GATE_DOU_A,  BOARD_GATE_DOU_B,  0);
}

void gate_set(gate_id_t id, uint8_t open)
{
    switch (id)
    {
    case GATE_BUCKET:  gate_drive(BOARD_GATE_ZHEN_A, BOARD_GATE_ZHEN_B, open); break;
    case GATE_COLLECT: gate_drive(BOARD_GATE_DOU_A,  BOARD_GATE_DOU_B,  open); break;
    default: break;
    }
}
