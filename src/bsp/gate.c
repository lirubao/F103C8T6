/**
 * @file  gate.c
 * @brief 门控/执行器输出实现（PA8~PA11，默认高=关；极性由 board.h 宏决定）
 */
#include "gate.h"
#include "board.h"

/* 四个执行器引脚统一为推挽输出：按 BOARD_OUT_ACTIVE_LOW 决定有效电平 */
static void out_pin_write(uint16_t pin, uint8_t on)
{
#if BOARD_OUT_ACTIVE_LOW
    HAL_GPIO_WritePin(BOARD_GATE_PORT, pin, on ? GPIO_PIN_RESET : GPIO_PIN_SET);
#else
    HAL_GPIO_WritePin(BOARD_GATE_PORT, pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
#endif
}

/* 多头单门（TC118S 双线）：INA 有效 + INB 无效 = 开门；两线均无效 = 关 */
static void gate_drive(uint16_t ina_pin, uint16_t inb_pin, uint8_t open)
{
    out_pin_write(ina_pin, open);
    out_pin_write(inb_pin, 0);
}

static uint16_t screw_out_pin(screw_out_t out)
{
    switch (out)
    {
    case SCREW_OUT_CLAMP:   return BOARD_SCREW_CLAMP_PIN;
    case SCREW_OUT_RELEASE: return BOARD_SCREW_RELEASE_PIN;
    case SCREW_OUT_UNLOAD:  return BOARD_SCREW_UNLOAD_PIN;
    case SCREW_OUT_FEED:    return BOARD_SCREW_FEED_PIN;
    default:                return 0;
    }
}

void gate_all_off(void)
{
    /* 四路全部回到无效电平（默认高） */
    HAL_GPIO_WritePin(BOARD_GATE_PORT,
                      BOARD_SCREW_CLAMP_PIN | BOARD_SCREW_RELEASE_PIN |
                      BOARD_SCREW_UNLOAD_PIN | BOARD_SCREW_FEED_PIN,
                      BOARD_OUT_ACTIVE_LOW ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void gate_init(void)
{
    gate_all_off();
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

void screw_out_set(screw_out_t out, uint8_t on)
{
    uint16_t pin = screw_out_pin(out);
    if (pin) out_pin_write(pin, on);
}

void screw_out_all_off(void)
{
    gate_all_off();
}

uint8_t gate_is_all_off(void)
{
    /* 输出关闭时对应 ODR 应为无效电平（默认高），用于安全状态自检 */
    uint16_t mask = (uint16_t)(BOARD_SCREW_CLAMP_PIN | BOARD_SCREW_RELEASE_PIN |
                               BOARD_SCREW_UNLOAD_PIN | BOARD_SCREW_FEED_PIN);
    uint16_t odr  = (uint16_t)(BOARD_GATE_PORT->ODR & mask);

#if BOARD_OUT_ACTIVE_LOW
    return (odr == mask) ? 1 : 0;
#else
    return (odr == 0) ? 1 : 0;
#endif
}
