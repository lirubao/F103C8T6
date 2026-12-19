/**
 * @file  weigh.c
 * @brief CS5551 称重 ADC：SPI 读码 + 滑动滤波 + 零点/比例换算
 *
 * ★ 以下三个宏是唯一需要按手册确认的地方：
 */
#define WEIGH_FRAME_BITS   24    /* 一帧位数 */
#define WEIGH_FILTER_N     8     /* 滑动平均点数 */
#define WEIGH_CS_ACTIVE_MS 2     /* 两次读之间的最小间隔（转换间隔不足会读重）*/

#include "stm32f1xx_hal.h"
#include "board.h"
#include "spi.h"
#include "weigh.h"

static weigh_cal_t s_cal;
static uint8_t     s_ready;

/* 滤波：环形缓冲 + 增量求和，单次采样 O(1) 而不是遍历求和 */
static int32_t  s_buf[WEIGH_FILTER_N];
static uint8_t  s_idx;
static uint8_t  s_filled;
static int32_t  s_sum;
static int32_t  s_last_raw;
static uint8_t  s_dbg[4]; /* 最近一帧的原始字节，供 HMI 诊断 SPI 对齐 */

/* 读一帧：CS 低 → 24 位 → CS 高；额外多读 1 字节用于诊断对齐 */
static int32_t cs5551_read_frame(void)
{
    uint8_t rx[4] = {0, 0, 0, 0};

    HAL_GPIO_WritePin(BOARD_ADC_PORT, BOARD_ADC_CS_PIN, GPIO_PIN_RESET);
    /* dummy 发送 0x00 取回 SDO 数据；CS 由软件管理，HAL 不做 NSS 动作 */
    HAL_SPI_Receive(&hspi2, rx, 4, 20);
    HAL_GPIO_WritePin(BOARD_ADC_PORT, BOARD_ADC_CS_PIN, GPIO_PIN_SET);

    s_dbg[0] = rx[0];
    s_dbg[1] = rx[1];
    s_dbg[2] = rx[2];
    s_dbg[3] = rx[3];

    /* 24 位二补码符号扩展 */
    int32_t raw = ((int32_t)rx[0] << 16) | ((int32_t)rx[1] << 8) | rx[2];
    if (raw & 0x00800000) raw |= 0xFF000000; /* 负数为补码，高 8 位补 1 */

    return raw;
}

void weigh_init(const weigh_cal_t *cal)
{
    HAL_GPIO_WritePin(BOARD_ADC_PORT, BOARD_ADC_CS_PIN, GPIO_PIN_SET); /* 空闲高 */

    s_idx = 0;
    s_filled = 0;
    s_sum = 0;
    s_last_raw = 0;
    s_cal = (weigh_cal_t){0};
    s_ready = 0;

    if (cal && cal->magic == WEIGH_CAL_MAGIC && cal->scale_q16 != 0)
    {
        s_cal = *cal;
        s_ready = 1;
    }
}

int32_t weigh_read_raw(void)
{
    int32_t raw = cs5551_read_frame();

    if (s_filled < WEIGH_FILTER_N)
    {
        s_buf[s_idx] = raw;
        s_sum += raw;
        s_filled++;
    }
    else
    {
        s_sum += raw - s_buf[s_idx]; /* 减去被覆盖的旧值 */
        s_buf[s_idx] = raw;
    }
    s_idx = (uint8_t)((s_idx + 1) % WEIGH_FILTER_N);

    s_last_raw = s_sum / s_filled;
    return s_last_raw;
}

int16_t weigh_grams(void)
{
    if (!s_ready) return 0;

    /* (raw - zero) / scale_per_gram × 10 → 0.1 g；用 int64 防溢出 */
    int64_t delta = (int64_t)(s_last_raw - s_cal.zero);
    int64_t g01   = (delta * 10 * 65536) / s_cal.scale_q16;

    if (g01 > 32767)  g01 = 32767;
    if (g01 < -32768) g01 = -32768;
    return (int16_t)g01;
}

uint8_t weigh_ready(void)
{
    return s_ready;
}

void weigh_tare(void)
{
    /* 只更新零点；是否“可换算重量”仍取决于是否已完成标定 */
    s_cal.zero = s_last_raw;
}

void weigh_calibrate(uint16_t ref_g01)
{
    if (ref_g01 == 0) return;

    /* 比例 = (当前码 - 零点) / 砝码克数 × 65536 */
    int32_t  span = s_last_raw - s_cal.zero;
    int64_t  q16  = ((int64_t)span * 65536) / (int64_t)ref_g01;

    if (q16 <= 0 || q16 > 0x7FFFFFFF) return; /* 读数方向反了或砝码重量不合理 */

    s_cal.scale_q16 = (int32_t)q16;
    s_cal.magic = WEIGH_CAL_MAGIC;
    s_ready = 1;
}

void weigh_get_cal(weigh_cal_t *out)
{
    if (out) *out = s_cal;
}

uint16_t weigh_dbg_word(uint8_t idx)
{
    idx = (uint8_t)((idx & 1U) * 2U);
    return (uint16_t)((s_dbg[idx] << 8) | s_dbg[idx + 1]);
}
