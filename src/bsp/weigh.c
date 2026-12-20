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
uint8_t g_weigh_raw[5];       /* 诊断用：最近一次 SPI 读到的 5 个原始字节 */
uint8_t g_weigh_hist[16][5];  /* 诊断用：最近 16 帧原始字节（环形） */
uint8_t g_weigh_hist_idx;     /* 环形缓冲写入位置 */
uint32_t g_weigh_chk[8];      /* 诊断用：初始化后回读的寄存器值 */
uint8_t  g_weigh_tx_ret;      /* 诊断用：最近一次 HAL_SPI_Transmit 返回码 */
uint8_t  g_weigh_rx_ret;      /* 诊断用：最近一次 HAL_SPI_Receive 返回码 */
uint16_t g_weigh_err;         /* 诊断用：SPI 调用失败累计次数 */
uint8_t  g_weigh_txbuf[5];    /* 诊断用：最近一次写帧实际发送的 5 个字节 */
uint8_t  g_weigh_stage;       /* 诊断用：初始化推进到的步骤号 */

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

/* 统一收发：清 OVR 后再调用 HAL，并记录返回码便于 SWD 诊断 */
static void spi_tx(const uint8_t *buf, uint16_t len)
{
    __HAL_SPI_CLEAR_OVRFLAG(&hspi2);
    g_weigh_tx_ret = (uint8_t)HAL_SPI_Transmit(&hspi2, (uint8_t *)buf, len, 20);
    if (g_weigh_tx_ret != HAL_OK) g_weigh_err++;
}

static void spi_rx(uint8_t *buf, uint16_t len)
{
    __HAL_SPI_CLEAR_OVRFLAG(&hspi2);
    g_weigh_rx_ret = (uint8_t)HAL_SPI_Receive(&hspi2, buf, len, 20);
    if (g_weigh_rx_ret != HAL_OK) g_weigh_err++;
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
    for (uint8_t i = 0; i < 5; i++) g_weigh_txbuf[i] = buf[i]; /* 诊断：记录发送内容 */
    spi_tx(buf, 5);
    HAL_GPIO_WritePin(BOARD_ADC_PORT, BOARD_ADC_CS_PIN, GPIO_PIN_SET);
}

uint32_t weigh_reg_read(uint8_t addr)
{
    uint8_t cmd = reg_cmd(addr, 1);
    uint8_t rx[4] = {0};

    HAL_GPIO_WritePin(BOARD_ADC_PORT, BOARD_ADC_CS_PIN, GPIO_PIN_RESET);
    spi_tx(&cmd, 1);
    spi_rx(rx, 4);
    HAL_GPIO_WritePin(BOARD_ADC_PORT, BOARD_ADC_CS_PIN, GPIO_PIN_SET);

    return ((uint32_t)rx[0] << 24) | ((uint32_t)rx[1] << 16) | ((uint32_t)rx[2] << 8) | rx[3];
}

/* 读一帧：rx[0] 为 8 个转换时钟（此时 SDO 尚未输出数据，读到 0），
 * rx[1..4] 为 32 位转换结果。手册 5.6 CONV_DATA：bit[31:1] 为 31 位有符号
 * 补码，bit[0] 为本次转换的信号通道号，故取值时需算术右移 1 位 */
static int32_t cs5551_read_frame(void)
{
    uint8_t rx[5] = {0};

    spi_rx(rx, 5); /* CS 在连续转换期间保持低 */

    for (uint8_t i = 0; i < 5; i++) g_weigh_raw[i] = rx[i];

    /* 诊断：把原始字节存入环形缓冲，供 SWD 一次性读取观察对齐/稳定性 */
    for (uint8_t i = 0; i < 5; i++) g_weigh_hist[g_weigh_hist_idx][i] = rx[i];
    g_weigh_hist_idx = (uint8_t)((g_weigh_hist_idx + 1) & 0x0F);

    uint32_t word = ((uint32_t)rx[1] << 24) | ((uint32_t)rx[2] << 16) |
                    ((uint32_t)rx[3] << 8) | (uint32_t)rx[4];

    s_last_frame = word;
    return (int32_t)word >> 1; /* 算术右移丢弃 bit0 通道位，保留符号 */
}

/* 初始化阶段的延时：weigh_init() 在调度器启动前执行，此时 HAL_Delay() 依赖的
 * SysTick 可能尚未运行会死等，故改用 DWT 周期计数器做忙等（72 MHz 不依赖中断）*/
static void weigh_delay_ms(uint32_t ms)
{
    if ((DWT->CTRL & DWT_CTRL_CYCCNTENA_Msk) == 0U)
    {
        CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
        DWT->CYCCNT = 0U;
        DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    }

    uint32_t cycles = ms * (SystemCoreClock / 1000U);
    uint32_t start  = DWT->CYCCNT;

    while ((DWT->CYCCNT - start) < cycles) { }
}

/* 注意：weigh_init() 由 head_init() 在调度器启动前调用，此时 osDelay() 不会真正
 * 延时，延时统一走 weigh_delay_ms() */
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

    /* 上电配置：SPI 复位 → 系统复位 → 系统寄存器 → 转换设置 → 连续转换 */
    spi_reset();
    g_weigh_stage = 1;
    /* 诊断：写入前读 GAIN_CH0 默认值（应为 0x02000000），用于判断读通路是否正常 */
    g_weigh_chk[0] = weigh_reg_read(1);
    g_weigh_stage = 2;

    reg_write(6, 0x80000000U);  /* SYS_CONF0.RS_SYS 系统复位 */
    g_weigh_stage = 3;
    /* 复位期间芯片不响应 SPI（读回恒为 0），不能用读回判断复位是否完成，
     * 必须固定等待 ≥10 ms，否则后续所有配置写入都会被丢弃 */
    weigh_delay_ms(20);
    g_weigh_stage = 4;

    /* SYS_CONF1：上电默认 ADCPDN=0（ADC 关闭），必须置 1 才有转换结果。
     * 0x00010210 = ADCPDN(D16) | ADITA=10(D9:8) | CKMODE0(D4)，为手册 11.2 推荐值 */
    reg_write(7, 0x00010210U);
    g_weigh_stage = 5;
    /* SYS_CONF2：DR≤400 Hz 时 DMODE 建议配置为 10（D17:16）*/
    reg_write(8, 0x00020000U);
    g_weigh_stage = 6;
    weigh_delay_ms(10);         /* 等模拟前端稳定后再启动转换 */
    g_weigh_stage = 7;

    reg_write(4, ((uint32_t)WEIGH_DR_CODE << 4) | WEIGH_GA_CODE); /* CONV_CONF0 */
    reg_write(0, 0x00000000U);  /* OS_CH0：偏移校准=0（默认值）*/
    /* GAIN_CH0 默认 0x02000000 表示 Gain=1.00；写 0 会把增益乘成 0，
     * 导致输出恒为 0，切勿写 0 */
    reg_write(1, 0x02000000U);  /* GAIN_CH0：增益校准=1.00（默认值）*/
    g_weigh_stage = 8;

    /* 诊断：写完回读，确认写命令是否被芯片接受
     * chk[0]=写前 GAIN 默认值  chk[1]=SYS_CONF0  chk[2]=SYS_CONF1
     * chk[3]=SYS_CONF2         chk[4]=写后 GAIN
     * 连续转换期间 CS 不能翻转，故必须在启动转换前读 */
    g_weigh_chk[1] = weigh_reg_read(6);
    g_weigh_chk[2] = weigh_reg_read(7);
    g_weigh_chk[3] = weigh_reg_read(8);
    g_weigh_chk[4] = weigh_reg_read(1);
    g_weigh_stage = 9;

    /* 诊断：往不影响转换的 D_TARG(0x9) 写一个已知值并回读，
     * 用于判断写通路是"数据字节丢失"还是"位错位" */
    g_weigh_chk[5] = weigh_reg_read(9);          /* 默认应为 0x3FFFFFFF */
    reg_write(9, 0x12345678U);
    g_weigh_chk[6] = weigh_reg_read(9);          /* 正常应为 0x12345678 */
    g_weigh_stage = 10;

    /* 启动连续转换后 CS 保持低，直到下次复位 */
    HAL_GPIO_WritePin(BOARD_ADC_PORT, BOARD_ADC_CS_PIN, GPIO_PIN_RESET);
    uint8_t cmd = CMD_CONV_CONT;
    spi_tx(&cmd, 1);
    g_weigh_stage = 11;

    weigh_delay_ms(20); /* 等第一次转换完成，避免首个采样读到 SDO 高阻 */
    g_weigh_stage = 12;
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
