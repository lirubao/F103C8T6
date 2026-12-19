/**
 * @file  weigh.h
 * @brief CS5551 称重 ADC 驱动（SPI2：PB12 CS / PB13 SCLK / PB14 SDO / PB15 SDI）
 *
 * 协议依据：CS5552 规格书第 4/5 章（同系列同一套 SPI 命令帧），
 * 并用实测工程交叉验证了命令字（0x00/0x09/0x21/0x30/0x39/0x41/0x82）。
 * CS5551 为单通道版本，只使用 ADDR=0x0/0x1（OS_CH0/GAIN_CH0）。
 *
 * 数据流：连续转换 → 每周期读 32 位 → 取 bit[31:1](31 位补码) → 滤波 → 零点/比例 → 0.1 g
 *
 * ★ 硬件注意：芯片要求 SDO 外部上拉（未转换完成时为高阻），本板 R27 是下拉。
 *   因此不依赖 SDO 就绪电平，改为按时间节拍读取（10 ms 周期 > 5 ms 转换周期，读数必有效）。
 */
#ifndef __WEIGH_H
#define __WEIGH_H

#include <stdint.h>

/* 校准参数（掉电保存在 Flash，由 app/params 负责存取）*/
typedef struct
{
    uint32_t magic;    /* WEIGH_CAL_MAGIC 表示已标定 */
    int32_t  zero;     /* 空秤原始码（去皮值）*/
    int32_t  scale_q8; /* 每 1.0 g 对应的原始码，Q8 定点（×256）*/
} weigh_cal_t;

#define WEIGH_CAL_MAGIC 0x43414C32U /* "CAL2"：与旧 24 位解析不兼容，换了 magic */

/* 初始化：上电复位芯片 + 配置增益/码率 + 启动连续转换；cal 可为 NULL */
void weigh_init(const weigh_cal_t *cal);

/* 读一帧转换结果（内部滤波），返回原始码 */
int32_t weigh_read_raw(void);

/* 当前重量，单位 0.1 g，可为负 */
int16_t weigh_grams(void);

/* 是否已完成标定 */
uint8_t weigh_ready(void);

/* 去皮：以当前原始码为新的零点 */
void weigh_tare(void);

/* 标定：秤上放 ref_g01 单位(0.1g)的标准砝码后调用，重算比例 */
void weigh_calibrate(uint16_t ref_g01);

/* 读取当前校准值（供 app 保存到 Flash）*/
void weigh_get_cal(weigh_cal_t *out);

/* 诊断：最近一帧 32 位原始数据字（idx=0 高 16 位，idx=1 低 16 位）*/
uint16_t weigh_dbg_word(uint8_t idx);

/* 诊断：读回芯片寄存器（ADDR 见协议，失败返回 0）*/
uint32_t weigh_reg_read(uint8_t addr);

#endif /* __WEIGH_H */
