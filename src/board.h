/**
 * @file  board.h
 * @brief 本板（自研 STM32F103C8T6 板）业务侧引脚定义与输入读取
 *
 * 依据《引脚分布文档.md》。引脚模式（推挽/上拉/模拟、SWJ 与 CAN 重映射）已由
 * CubeMX 生成的 Core/Src/gpio.c、can.c、stm32f1xx_hal_msp.c 完成，配置来源是
 * STM32F103C8.ioc。这里只提供业务代码可读的引脚宏和两个输入读取接口。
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

/* ── 反馈采样（§3.2/§3.3，模拟输入）────────────────────────── */
#define BOARD_FEEDBACK_PORT GPIOA
#define BOARD_FEEDBACK_PINS (GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_6 | GPIO_PIN_7)
/* PA4=振门、PA5=抖门、PA6=副振、PA7=主振 */

/* 6 位拨码原始值（1 = OFF，0 = ON）：
 * bit0 主/从、bit1 开/关、bit2 addr0、bit3 addr1、bit4 addr2、bit5 addr3 */
uint8_t board_dip_get(void);

/* 光耦输入（1 = 外部触点闭合）：bit0 = SN1(PC13)、bit1 = SN2(PC14) */
uint8_t board_opto_get(void);

#endif /* __BOARD_H */
