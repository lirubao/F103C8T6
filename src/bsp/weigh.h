/**
 * @file  weigh.h
 * @brief CS5551 称重 ADC 驱动（SPI2：PB12 CS / PB13 SCLK / PB14 SDO / PB15 SDI）
 *
 * 数据流：CS5551 原始码 → 滑动滤波 → 零点/比例换算 → 0.1 g 重量
 *
 * ★ 时序假设（拿到 CS5551 手册后请核对 weigh.c 顶部的宏）：
 *   1. CS 低有效，每次拉低读出一帧转换结果，读完拉高
 *   2. 一帧 24 位、二补码、MSB 先行、无状态位
 *   3. SPI 模式由 CubeMX 的 spi.c 决定（当前 CPOL=Low / CPHA=1Edge，1.125 MHz）
 *   若实际是“先读状态字节再读数据”的芯片，只需改 weigh_read_raw() 一处。
 */
#ifndef __WEIGH_H
#define __WEIGH_H

#include <stdint.h>

/* 校准参数（掉电保存在 Flash，由 app/params 负责存取）*/
typedef struct
{
    uint32_t magic;     /* WEIGH_CAL_MAGIC 表示已标定 */
    int32_t  zero;      /* 空秤原始码（去皮值）*/
    int32_t  scale_q16; /* 每 1.0 g 对应的原始码，Q16 定点 */
} weigh_cal_t;

#define WEIGH_CAL_MAGIC 0x43414C31U /* "CAL1" */

/* 初始化：传入已加载的校准值；cal 为 NULL 或未标定时只有原始码可用 */
void weigh_init(const weigh_cal_t *cal);

/* 滤波后的原始码（24 位有符号扩展）*/
int32_t weigh_read_raw(void);

/* 当前重量，单位 0.1 g，可为负 */
int16_t weigh_grams(void);

/* 是否已完成标定（未标定时 head 状态机走时长降级）*/
uint8_t weigh_ready(void);

/* 去皮：以当前原始码为新的零点 */
void weigh_tare(void);

/* 标定：秤上放 ref_g01 单位(0.1g)的标准砝码后调用，重算比例 */
void weigh_calibrate(uint16_t ref_g01);

/* 读取当前校准值（供 app 保存到 Flash）*/
void weigh_get_cal(weigh_cal_t *out);

/* 诊断：最近一帧原始字节，idx=0 → byte0/1，idx=1 → byte2/3
 * 用于确认 SPI 帧对齐（接上传感器后看 4x21/4x22 是否有合理变化）*/
uint16_t weigh_dbg_word(uint8_t idx);

#endif /* __WEIGH_H */
