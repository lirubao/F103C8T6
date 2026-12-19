/**
 * @file  weigh.c
 * @brief CS5551 称重 ADC：SPI 命令帧 + 连续转换读取 + 滤波 + 零点/比例换算
 *
 * 寄存器地址（与 CS5552 同系列，单通道只用 CH0）：
 *   0x0 OS_CH0     偏移校准值（32 位补码）
 *   0x1 GAIN_CH0   增益校准值
 *   0x4 CONV_CONF0 转换设置：D7:4=DR(码率) D2:0=GA(增益)
 *   0x6 SYS_CONF0  D31=RS_SYS 系统复位
 *   0x7 SYS_CONF1
 *   0x8 SYS_CONF2
 *   0xA CONV_DATA  转换结果（bit31:1 为 31 位补码，bit0=通道号）
 *
 * 命令字节：bit7=0 读写帧 / =1 转换帧；bit6:3=ADDR；bit2=R/W；bit1=ARRAY；bit0=奇校验
 */
#include "cmsis_os.h"
#include "stm32f1xx_hal.h"
#include "board.h"
#include "spi.h"
#include "weigh.h"

/* ── 工艺配置 ─────────────────────────────────────────────── */
#define WEIGH_DR_CODE   0x8 /* 码率 200 Hz（0x8=200Hz，0x9=100，0xA=50，0xC=12.5，0xD=6.25）*/
#define WEIGH_GA_CODE   0x1 /* 增益 ×128（0=×64, 1=×128, 6=×1, 4=×4, 5=×8, 7=×2）*/
#define WEIGH_FILTER_N  8   /* 滑动平均点数 */

/* 命令帧常量（奇校验已算入）*/
#define CMD_CONV_CONT   0x82 /* 连续转换，使用 CONV_CONF00 */

static weigh_cal_t s_cal;
static uint8_t     s_ready;

static int32_t s_buf[WEIGH_FILTER_N];
static uint8_t s_idx;
static uint8_t s_filled;
static int32_t s_sum;
static int32_t s_last_raw;
static uint32_t s_last_frame; /* 最近一帧 32 位数据，供诊断 */

/* bit7~bit1 中 1 的个数为奇数时返回 1（协议规定的 PC 位）*/
static uint8_t cmd_parity(uint8_t v)
{
    uint8_t ones = 0;

    v &= 0xFE;
    for (uint8_t i = 1; i < 8; i++) if (v & (1U << i)) ones++;
    return (uint8_t)(ones & 1U);
}

static uint8_t reg_cmd(uint8_t addr, uint8_t read)
{
    uint8_t b = (uint8_t)(((addr & 0x0F) << 3) | (read ? 0x04 : 0x00));
    return (uint8_t)(b | cmd_parity(b));
}

static void spi_tx(const uint8_t *buf, uint16_t len)
{
    HAL_SPI_Transmit(&hspi2, (uint8_t *)buf, len, 20);
}

/* SPI 界面复位：0x00 0xA5 0xFF 0x5A 序列 */
static void spi_reset(void)
{
    static const uint8_t seq[4] = {0x00, 0xA5, 0xFF, 0x5A};

    HAL_GPIO_WritePin(BOARD_ADC_PORT, BOARD_ADC_CS_PIN, GPIO_PIN_RESET);
    spi_tx(seq, 4);
    HAL_GPIO_WritePin(BOARD_ADC_PORT, BOARD_ADC_CS_PIN, GPIO_PIN_SET);
}

static void reg_write(uint8_t addr, uint32_t value)
{
    uint8_t buf[5] = {reg_cmd(addr, 0),
                      (uint8_t)(value >> 24), (uint8_t)(value >> 16),
                      (uint8_t)(value >> 8),  (uint8_t)value};

    HAL_GPIO_WritePin(BOARD_ADC_PORT, BOARD_ADC_CS_PIN, GPIO_PIN_RESET);
    spi_tx(buf, 5);
    HAL_GPIO_WritePin(BOARD_ADC_PORT, BOARD_ADC_CS_PIN, GPIO_PIN_SET);
}

uint32_t weigh_reg_read(uint8_t addr)
{
    uint8_t cmd = reg_cmd(addr, 1);
    uint8_t rx[4] = {0};

    HAL_GPIO_WritePin(BOARD_ADC_PORT, BOARD_ADC_CS_PIN, GPIO_PIN_RESET);
    spi_tx(&cmd, 1);
    HAL_SPI_Receive(&hspi2, rx, 4, 20);
    HAL_GPIO_WritePin(BOARD_ADC_PORT, BOARD_ADC_CS_PIN, GPIO_PIN_SET);

    return ((uint32_t)rx[0] << 24) | ((uint32_t)rx[1] << 16) | ((uint32_t)rx[2] << 8) | rx[3];
}

/* 读一帧：首字节为 8 个转换时钟（SDI 送 0x00），随后 4 字节为 32 位结果 */
static int32_t cs5551_read_frame(void)
{
    uint8_t rx[5] = {0};

    HAL_SPI_Receive(&hspi2, rx, 5, 20); /* CS 在连续转换期间保持低 */

    s_last_frame = ((uint32_t)rx[1] << 24) | ((uint32_t)rx[2] << 16) |
                   ((uint32_t)rx[3] << 8)  | rx[4];

    /* bit0 = 通道号，bit31:1 为 31 位有符号补码（算术右移保留符号）*/
    return (int32_t)s_last_frame >> 1;
}

void weigh_init(const weigh_cal_t *cal)
{
    HAL_GPIO_WritePin(BOARD_ADC_PORT, BOARD_ADC_CS_PIN, GPIO_PIN_SET);
    s_idx = 0;
    s_filled = 0;
    s_sum = 0;
    s_last_raw = 0;
    s_last_frame = 0;
    s_cal = (weigh_cal_t){0};
    s_ready = 0;

    if (cal && cal->magic == WEIGH_CAL_MAGIC && cal->scale_q8 != 0)
    {
        s_cal = *cal;
        s_ready = 1;
    }

    /* 上电配置：SPI 复位 → 系统复位 → 转换设置 → 连续转换 */
    spi_reset();
    reg_write(6, 0x80000000U);  /* SYS_CONF0.RS_SYS 系统复位 */
    osDelay(20);                /* 手册：复位位 10 ms 后自动清 0 */

    reg_write(4, ((uint32_t)WEIGH_DR_CODE << 4) | WEIGH_GA_CODE); /* CONV_CONF0 */
    reg_write(0, 0);            /* OS_CH0 偏移清零 */
    reg_write(1, 0);            /* GAIN_CH0 增益清零 */

    /* 启动连续转换后 CS 保持低，直到下次复位 */
    HAL_GPIO_WritePin(BOARD_ADC_PORT, BOARD_ADC_CS_PIN, GPIO_PIN_RESET);
    uint8_t cmd = CMD_CONV_CONT;
    spi_tx(&cmd, 1);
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

    /* (raw - zero) / scale_per_gram × 10 → 0.1 g；Q8 比例，int64 防溢出 */
    int64_t delta = (int64_t)(s_last_raw - s_cal.zero);
    int64_t g01   = (delta * 10 * 256) / s_cal.scale_q8;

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

    /* 比例 = (当前码 - 零点) / 砝码克数 × 256 */
    int32_t span = s_last_raw - s_cal.zero;
    int64_t q8   = ((int64_t)span * 256) / (int64_t)ref_g01;

    if (q8 <= 0 || q8 > 0x7FFFFFFF) return; /* 读数方向反了或砝码重量不合理 */

    s_cal.scale_q8 = (int32_t)q8;
    s_cal.magic = WEIGH_CAL_MAGIC;
    s_ready = 1;
}

void weigh_get_cal(weigh_cal_t *out)
{
    if (out) *out = s_cal;
}

uint16_t weigh_dbg_word(uint8_t idx)
{
    return (idx & 1U) ? (uint16_t)(s_last_frame & 0xFFFF)
                      : (uint16_t)(s_last_frame >> 16);
}
