/**
 * @file  board.h
 * @brief 本板（自研 STM32F103C8T6 板）业务侧引脚定义与输入读取
 *
 * 依据《引脚分布文档.md》。引脚模式（推挽/上拉/模拟、SWJ 与 CAN 重映射）已由
 * CubeMX 生成的 Core/Src/gpio.c、can.c、stm32f1xx_hal_msp.c 完成，配置来源是
 * STM32F103C8.ioc。这里只提供业务代码可读的引脚宏和光耦输入读取接口。
 *
 * 硬件极性（见文档 §3、§7.9）：
 *   - 门控 PA8~PA11：PNP 反相，低 = 门动作
 *   - 蜂鸣器 PA1：高 = 响
 *   - 步进 PB0/PB1/PB10/PB11：NPN 开集，MCU 高 = 输出拉低
 *   - CS5551 CS# PB12：低 = 选中
 */
#ifndef __BOARD_H
#define __BOARD_H

#include "main.h"

/* ── 蜂鸣器（§3.7）─────────────────────────────────────────── */
#define BOARD_BUZZER_PORT GPIOA
#define BOARD_BUZZER_PIN  GPIO_PIN_1

/* ── 步进电机（§3.4）───────────────────────────────────────── */
#define BOARD_STEPPER_PORT   GPIOB
#define BOARD_STEP1_STEP_PIN GPIO_PIN_0  /* J12.1 步进 1 STEP */
#define BOARD_STEP1_DIR_PIN  GPIO_PIN_1  /* J12.2 步进 1 DIR  */
#define BOARD_STEP2_STEP_PIN GPIO_PIN_10 /* J11.1 步进 2 STEP */
#define BOARD_STEP2_DIR_PIN  GPIO_PIN_11 /* J11.2 步进 2 DIR  */

/* ── 振门/抖门（§3.3，低有效）───────────────────────────────── */
#define BOARD_GATE_PORT   GPIOA
#define BOARD_GATE_ZHEN_B GPIO_PIN_8  /* 振门 INB → IC13.3 */
#define BOARD_GATE_ZHEN_A GPIO_PIN_9  /* 振门 INA → IC13.2 */
#define BOARD_GATE_DOU_B  GPIO_PIN_10 /* 抖门 INB → IC12.3 */
#define BOARD_GATE_DOU_A  GPIO_PIN_11 /* 抖门 INA → IC12.2 */

/* ── CS5551 称重 ADC（§3.1，SPI2）───────────────────────────── */
#define BOARD_ADC_PORT     GPIOB
#define BOARD_ADC_CS_PIN   GPIO_PIN_12 /* CS#，低有效（NSS 软件管理）*/
#define BOARD_ADC_SCLK_PIN GPIO_PIN_13
#define BOARD_ADC_MISO_PIN GPIO_PIN_14 /* SDO：ADC → MCU */
#define BOARD_ADC_MOSI_PIN GPIO_PIN_15 /* SDI：MCU → ADC */

/* ── 螺旋模式执行器映射（复用 PA8~PA11，提案，需实测确认）────── */
/* 多头模式下 PA8/PA9 为振门对、PA10/PA11 为抖门对（见 gate.h）；
 * 螺旋模式下暂按单线低有效映射，具体脚位/极性需按原理图实测确认 */
#define BOARD_SCREW_CLAMP_PIN   GPIO_PIN_8  /* 夹袋 */
#define BOARD_SCREW_RELEASE_PIN GPIO_PIN_9  /* 松袋 */
#define BOARD_SCREW_UNLOAD_PIN  GPIO_PIN_10 /* 卸料 */
#define BOARD_SCREW_FEED_PIN    GPIO_PIN_11 /* 供料 */
#define BOARD_OUT_ACTIVE_LOW    1           /* 1=低电平动作（PNP 反相） */

/* ── 蜂鸣器极性（1=高电平响，按提示词；若实测相反改 0）─────── */
#define BOARD_BUZZER_ACTIVE_HIGH 1

/* ── 未使用/悬空引脚 ────────────────────────────────────────── */
#define BOARD_PA0_PORT GPIOA
#define BOARD_PA0_PIN  GPIO_PIN_0 /* 仅输入上拉，禁止配置为输出 */

/* ── 反馈采样（§3.2/§3.3，模拟输入）────────────────────────── */
#define BOARD_FEEDBACK_PORT GPIOA
#define BOARD_FEEDBACK_PINS (GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_6 | GPIO_PIN_7)
/* 多头：PA4=振门、PA5=抖门、PA6=副振、PA7=主振；
 * 螺旋：PA4=夹袋、PA5=松袋、PA6=卸料、PA7=供料（提案，需实测确认） */

/* 光耦输入（1 = 外部触点闭合）：bit0 = SN1(PC13)、bit1 = SN2(PC14) */
uint8_t board_opto_get(void);

/* 消抖后的光耦输入（需 opto_poll 周期采样后有效，位定义同上） */
uint8_t board_opto_get_debounced(void);

/* 上电早期初始化：确认 AFIO 时钟并关闭 JTAG 保留 SWD（幂等） */
void board_early_init(void);

#endif /* __BOARD_H */
