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
 *   因此不依赖 SDO 就绪电平，改为按 10 ms 节拍读取；50 Hz 码率下读到的高阻帧为 0，
 *   由 weigh_read_raw() 丢弃（只保留有效转换结果）。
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

/* 校准状态（对应 Modbus 0x002C 与 HMI 提示） */
typedef enum
{
    WEIGH_CAL_IDLE = 0,     /* 空闲 */
    WEIGH_CAL_WAIT_ZERO,    /* 零点校准：等待读数稳定 */
    WEIGH_CAL_SAMPLE_ZERO,  /* 零点校准：采样中 */
    WEIGH_CAL_WAIT_SPAN,    /* 砝码校准：等待读数稳定 */
    WEIGH_CAL_SAMPLE_SPAN,  /* 砝码校准：采样中 */
    WEIGH_CAL_OK,           /* 校准成功 */
    WEIGH_CAL_FAIL          /* 超时/条件不满足/比例非法 */
} weigh_cal_state_t;

/* 称重标志位（对应 Modbus 0x0026） */
#define WF_STABLE      (1u << 0) /* 读数稳定（慢滤波连续判稳） */
#define WF_ZERO_VALID  (1u << 1) /* 零点有效 */
#define WF_SETTLED     (1u << 2) /* 定值到达（业务层置位） */
#define WF_CALIBRATED  (1u << 3) /* 已完成砝码标定 */
#define WF_TRACKING    (1u << 4) /* 零点跟踪进行中 */
#define WF_EMPTY       (1u << 5) /* 空秤判定 */
#define WF_FRAME_OK    (1u << 6) /* 最近有有效转换帧 */
#define WF_CAL_BUSY    (1u << 7) /* 校准进行中 */

/* 上电自检错误位（weigh_self_test 返回值） */
#define WEIGH_ST_SPI_ERR   (1u << 0) /* SPI 收发有失败 */
#define WEIGH_ST_GAIN      (1u << 1) /* GAIN_CH0 回读不符 */
#define WEIGH_ST_TARG      (1u << 2) /* D_TARG 写读通路不符 */
#define WEIGH_ST_NO_FRAME  (1u << 3) /* 连续无有效转换帧超时 */
#define WEIGH_ST_SAT       (1u << 4) /* 采样出现饱和/异常帧 */

/* 初始化：上电复位芯片 + 配置增益/码率 + 启动连续转换；cal 可为 NULL */
void weigh_init(const weigh_cal_t *cal);

/* 读一帧转换结果（内部滤波），返回原始码 */
int32_t weigh_read_raw(void);

/* 当前重量，单位 0.1 g；空载噪声产生的负值按 0 返回（兼容旧 HMI） */
int16_t weigh_grams(void);

/* 有符号重量 0.1 g（快滤波，含重量补偿，供状态机判定/标定使用） */
int16_t weigh_grams_signed(void);

/* 0.01 g 高精度重量（快滤波，含重量补偿，供 32 位寄存器/定值判定） */
int32_t weigh_centi_grams(void);

/* 稳定显示重量（慢滤波，约 1.28 s 窗口，大跳变立即跟随），供 HMI 显示 */
int16_t weigh_grams_stable(void);

/* 是否已完成标定 */
uint8_t weigh_ready(void);

/* 当前标志位（WF_* 组合）与校准状态 */
uint16_t weigh_flags(void);
uint8_t  weigh_cal_state(void);

/* 上电自检结果位（WEIGH_ST_* 组合），0=通过 */
uint8_t  weigh_self_test(void);

/* 重量补偿，单位 0.01 g（由 app 参数同步；0.1g 输出会四舍五入） */
void     weigh_set_compensation(int16_t comp_centi);

/* 业务层“定值到达”标志置位（供 Modbus 0x0026 bit2） */
void     weigh_settled_set(uint8_t on);

/* 称重 CS# 置空闲高电平（安全关断用） */
void     weigh_cs_idle(void);

/* 空载自动跟踪零点开关：仅空载待机时置 1，加料/放料期间置 0（避免把物料重量吃掉）*/
void weigh_zero_track_set(uint8_t enable);

/* 取零值延时（ms）：从“允许跟踪”到真正开始跟踪之间的稳定等待 */
void weigh_zero_settle_set(uint16_t ms);

/* 去皮：先等待读数稳定（约 2~10 s），再以去极值平均的原始码为新的零点 */
void weigh_tare(void);

/* 标定：秤上放 ref_g01 单位(0.1g)的标准砝码后调用（等待稳定后生效，最长约 12 s）*/
void weigh_calibrate(uint16_t ref_g01);

/* 取消当前去皮/标定请求（状态回空闲，不改动已有校准值） */
void weigh_cal_cancel(void);

/* 去皮/标定是否刚执行完成（完成事件只返回一次，供 app 落盘 Flash）*/
uint8_t weigh_apply_done(void);

/* 读取当前校准值（供 app 保存到 Flash）*/
void weigh_get_cal(weigh_cal_t *out);

/* 诊断：最近一帧 32 位原始数据字（idx=0 高 16 位，idx=1 低 16 位）*/
uint16_t weigh_dbg_word(uint8_t idx);

/* 诊断：读回芯片寄存器（ADDR 见协议，失败返回 0）*/
uint32_t weigh_reg_read(uint8_t addr);

#endif /* __WEIGH_H */
