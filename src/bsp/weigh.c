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
#define WEIGH_DR_CODE   0xA /* 码率 50 Hz（0x8=200Hz，0x9=100，0xA=50，0xC=12.5，0xD=6.25）*/
#define WEIGH_GA_CODE   0x1 /* 增益 ×128（0=×64, 1=×128, 6=×1, 4=×4, 5=×8, 7=×2）*/
#define WEIGH_FILTER_N  16  /* 控制用快滤波：50 Hz 有效帧 → 320 ms 窗口 */
#define WEIGH_SLOW_N    64  /* 显示用慢滤波：50 Hz 有效帧 → 1.28 s 窗口，进一步压低抖动 */
#define WEIGH_TRIM_LEN  2   /* 滚动滤波每帧额外剔除 1 个最大值 + 1 个最小值，防单帧尖峰 */
#define WEIGH_FILTER_M  (WEIGH_FILTER_N + WEIGH_TRIM_LEN) /* 快滤波环形缓冲长度 */
#define WEIGH_SLOW_M    (WEIGH_SLOW_N + WEIGH_TRIM_LEN)   /* 慢滤波环形缓冲长度 */
#define WEIGH_SLOW_JUMP 50000 /* 慢滤波突变阈值（原始码，约 3.8 g）*/
#define WEIGH_SLOW_JUMP_CONFIRM 3 /* 连续 3 帧（约 60 ms）越界才确认为真实装卸 */
#define WEIGH_AVG_N     64  /* 去皮/标定的采样次数：约 1.28 s 平均，提高标定精度 */
#define WEIGH_AVG_TRIM  8   /* 排序后两端各丢弃的帧数：剔除异常尖峰与瞬时抖动 */
/* 去皮/标定前的稳定判定：慢滤波每 1 s 变化 < 0.03 g 连续 2 次才开始采样 */
#define WEIGH_STABLE_STEP_N   50  /* 判定间隔：50 个有效帧 = 1 s */
#define WEIGH_STABLE_OK_N     2   /* 连续满足次数（约 2 s）*/
#define WEIGH_STABLE_BAND_PCT 3   /* 允许变化量：每克码数的 3%（0.03 g）*/
#define WEIGH_STABLE_TIMEOUT  500 /* 最长等待 10 s，超时兜底直接采样 */
/* 空载自动跟踪零点：读数长期贴近零点时缓慢修正零点，抵消温漂/卸载迟滞 */
#define WEIGH_TRACK_BAND_G01 10   /* 进入跟踪的容差：±1.0 g（0.1 g 单位）*/
#define WEIGH_TRACK_HOLD_N   150  /* 连续落在容差带内的有效帧数（50 Hz → 3 s）*/
#define WEIGH_TRACK_DIV      64   /* 每帧修正误差的 1/64，平滑逼近 */
#define WEIGH_TRACK_RATE     1000 /* 每帧最大修正 1/1000 g（50 Hz → 0.05 g/s）*/
/* 未标定时的临时比例：按 1000 码/g 估算，仅让 HMI 在标定前也能看到读数变化 */
#define WEIGH_DEFAULT_SCALE_Q8 (1000LL * 256)
/* 原始码饱和/越界判定：31 位补码最大约 ±0x3FFFFFFF，接近满幅视为异常帧 */
#define WEIGH_RAW_SAT_LIMIT    0x3FFFFF00
#define WEIGH_NO_FRAME_MAX     50   /* 50 次采样×10 ms = 500 ms 无有效帧判故障 */
#define WEIGH_SETTLE_FRAME_MS  20   /* 有效帧周期约 20 ms（50 Hz 码率） */

/* 命令帧常量（奇校验已算入）*/
#define CMD_CONV_CONT   0x82 /* 连续转换，使用 CONV_CONF00 */

static weigh_cal_t s_cal;
static uint8_t     s_ready;
static uint8_t     s_zero_valid; /* 零点是否可用（已标定或已取上电临时零点）*/

static int32_t s_buf[WEIGH_FILTER_M];
static uint8_t s_idx;
static uint8_t s_filled;
static int32_t s_sum;
static int32_t s_last_raw;

/* 显示用慢滤波：长窗口平均，遇大跳变（放/取砝码）直接重置，避免响应迟钝 */
static int32_t s_slow_buf[WEIGH_SLOW_M];
static uint8_t s_slow_idx;
static uint8_t s_slow_filled;
static int64_t s_slow_sum;
static int32_t s_slow_raw;
static uint8_t s_jump_cnt; /* 慢滤波连续越界帧计数，用于确认真实载荷跳变 */

static uint32_t s_last_frame; /* 最近一帧 32 位数据，供诊断 */

/* 空载自动跟踪零点状态 */
static uint16_t s_track_cnt;    /* 连续落在零点容差带内的有效帧计数 */
static uint8_t  s_track_enable; /* 是否允许跟踪：仅空载待机时由 app 打开 */

/* 去皮/标定请求：等待读数稳定后采样 WEIGH_AVG_N 帧，去极值平均再执行 */
static uint8_t  s_req;       /* 0=无 1=去皮 2=标定 */
static uint8_t  s_cal_state; /* weigh_cal_state_t：对外校准状态 */
static uint8_t  s_self_test; /* 上电自检错误位 WEIGH_ST_* */
static uint8_t  s_req_done;  /* 请求已执行完成，等待 app 落盘 */
static uint16_t s_req_ref;   /* 标定砝码重量，0.1 g */
static int32_t  s_req_buf[WEIGH_AVG_N]; /* 采样缓存，用于排序去极值 */
static int32_t  s_req_prev;  /* 稳定判定基准：上次判定时的慢滤波原始码 */
static uint16_t s_req_wait;  /* 稳定等待已用帧数（超时兜底）*/
static uint8_t  s_req_chk;   /* 距下次稳定判定的帧数 */
static uint8_t  s_req_ok;    /* 连续稳定次数 */
static uint8_t  s_req_cnt;

/* 有效帧监控、稳定判据、空秤、取零延时与重量补偿状态 */
static uint8_t  s_frame_ok;      /* 1=最近有有效转换帧 */
static uint16_t s_no_frame_cnt;  /* 连续无效帧调用次数 */
static uint16_t s_sat_cnt;       /* 饱和/异常帧累计（饱和后保留） */
static uint8_t  s_stable;        /* 连续稳定标志 */
static uint8_t  s_stable_ok;     /* 连续满足稳定的次数 */
static uint8_t  s_stable_chk;    /* 距下次稳定比较的帧计数 */
static int32_t  s_stable_prev;   /* 上次稳定比较的慢滤波原始码 */
static uint8_t  s_settled;       /* 定值到达（业务层置位） */
static uint16_t s_settle_ms;     /* 取零值延时（ms） */
static uint16_t s_settle_cnt;    /* 延时剩余有效帧数 */
static int16_t  s_comp_centi;    /* 重量补偿，0.01 g */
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

/* 有效帧判定：丢弃 0 帧（SDO 高阻）与接近满幅的饱和帧 */
static uint8_t frame_is_valid(int32_t raw)
{
    if (raw == 0) return 0;
    if (raw >= (int32_t)WEIGH_RAW_SAT_LIMIT) return 0;
    if (raw <= -(int32_t)WEIGH_RAW_SAT_LIMIT) return 0;
    return 1;
}

/* 复位连续稳定判据（跳变、校准值变化、上电初始化时调用） */
static void stable_reset(int32_t slow_raw)
{
    s_stable = 0;
    s_stable_ok = 0;
    s_stable_chk = 0;
    s_stable_prev = slow_raw;
}

/* 连续稳定判据：每 1 s 比较一次慢滤波变化，连续 2 次小于阈值置稳定 */
static void stable_process(int32_t slow_raw)
{
    int32_t per_g = (s_cal.scale_q8 > 0) ? (s_cal.scale_q8 / 256)
                                         : (int32_t)(WEIGH_DEFAULT_SCALE_Q8 / 256);
    int32_t band  = per_g * WEIGH_STABLE_BAND_PCT / 100;

    if (++s_stable_chk < WEIGH_STABLE_STEP_N) return;

    int32_t diff = slow_raw - s_stable_prev;
    if (diff <= band && diff >= -band)
    {
        if (s_stable_ok < WEIGH_STABLE_OK_N) s_stable_ok++;
        if (s_stable_ok >= WEIGH_STABLE_OK_N) s_stable = 1;
    }
    else
    {
        s_stable_ok = 0; /* 超出带宽即判不稳定，重新计数 */
        s_stable = 0;
    }
    s_stable_prev = slow_raw;
    s_stable_chk = 0;
}

/* 空载零点跟踪：仅当慢滤波读数持续贴近零点时，以限速步进修正零点；
 * 小容差 + 限速保证放上小物体不会被误判为空载而把重量“吃掉” */
static void zero_track(int32_t slow_raw)
{
    /* ±1.0 g 对应的原始码（scale_q8/256 为每克原始码）*/
    int32_t band = (s_cal.scale_q8 / 256) * WEIGH_TRACK_BAND_G01 / 10;
    int32_t err  = slow_raw - s_cal.zero;

    if (err > band || err < -band)
    {
        s_track_cnt = 0;
        return;
    }
    if (s_track_cnt < WEIGH_TRACK_HOLD_N)
    {
        s_track_cnt++;
        return;
    }

    int32_t step     = err / WEIGH_TRACK_DIV;
    int32_t max_step = s_cal.scale_q8 / (256 * WEIGH_TRACK_RATE); /* 每帧限速约 0.001 g */
    if (max_step < 1) max_step = 1;
    if (step >  max_step) step =  max_step;
    if (step < -max_step) step = -max_step;
    s_cal.zero += step;
}

/* 插入排序后取中间段平均：剔除两端极值（坏帧尖峰、装卸瞬时抖动） */
static int32_t trimmed_avg(int32_t *buf, uint8_t n)
{
    for (uint8_t i = 1; i < n; i++)
    {
        int32_t v = buf[i];
        uint8_t j = i;
        while (j > 0 && buf[j - 1] > v)
        {
            buf[j] = buf[j - 1];
            j--;
        }
        buf[j] = v;
    }

    int32_t sum = 0;
    uint8_t lo = WEIGH_AVG_TRIM;
    uint8_t hi = (uint8_t)(n - WEIGH_AVG_TRIM);
    for (uint8_t i = lo; i < hi; i++) sum += buf[i];
    return sum / (hi - lo);
}

/* 滚动去极值平均：去掉窗口内 1 个最大值和 1 个最小值后求平均，
 * 单帧坏值（SPI 误码、瞬态尖峰）不会整窗拉偏；filled 为 3 以下时退化为普通平均 */
static int32_t ring_trimmed_avg(const int32_t *buf, uint8_t filled, int64_t sum)
{
    if (filled < 3) return (int32_t)(sum / filled);

    int32_t mn = buf[0];
    int32_t mx = buf[0];
    for (uint8_t i = 1; i < filled; i++)
    {
        int32_t v = buf[i];
        if (v < mn) mn = v;
        if (v > mx) mx = v;
    }
    return (int32_t)((sum - mn - mx) / (filled - 2));
}

/* 去皮/标定采样推进：先等待读数稳定，再采样去极值平均后执行 */
static void request_process(int32_t raw, int32_t slow_raw)
{
    /* 稳定判定：慢滤波每 1 s 比较一次，连续 2 次变化 < 0.03 g 才开始采样；
     * 超时未稳定判失败，不强行采样（防止误触/坏零点/坏比例） */
    if (s_req_ok < WEIGH_STABLE_OK_N)
    {
        if (s_req_wait >= WEIGH_STABLE_TIMEOUT)
        {
            s_req = 0;
            s_req_ok = 0;
            s_req_chk = 0;
            s_req_cnt = 0;
            s_cal_state = WEIGH_CAL_FAIL;
            return;
        }
        s_req_wait++;
        if (++s_req_chk >= WEIGH_STABLE_STEP_N)
        {
            int32_t per_g = (s_cal.scale_q8 > 0) ? (s_cal.scale_q8 / 256)
                                                 : (int32_t)(WEIGH_DEFAULT_SCALE_Q8 / 256);
            int32_t band  = per_g * WEIGH_STABLE_BAND_PCT / 100;
            int32_t diff  = slow_raw - s_req_prev;

            s_req_ok   = (diff <= band && diff >= -band) ? (uint8_t)(s_req_ok + 1) : 0;
            s_req_prev = slow_raw;
            s_req_chk  = 0;
        }
        if (s_req_ok < WEIGH_STABLE_OK_N) return;

        /* 稳定后才进入采样阶段，供 HMI 显示校准进度 */
        s_cal_state = (s_req == 1) ? WEIGH_CAL_SAMPLE_ZERO : WEIGH_CAL_SAMPLE_SPAN;
    }

    s_req_buf[s_req_cnt++] = raw;
    if (s_req_cnt < WEIGH_AVG_N) return;

    int32_t avg = trimmed_avg(s_req_buf, WEIGH_AVG_N);

    if (s_req == 1)
    {
        s_cal.zero = avg;
        s_zero_valid = 1;
        s_req_done = 1;
        s_cal_state = WEIGH_CAL_OK;
    }
    else
    {
        /* 比例 = 每 1.0 g 对应原始码 × 256；s_req_ref 单位 0.1 g，故分子多乘 10 */
        int32_t span = avg - s_cal.zero;
        int64_t q8   = ((int64_t)span * 256 * 10) / (int64_t)s_req_ref;
        if (q8 > 0 && q8 <= 0x7FFFFFFF) /* 方向反了或砝码重量不合理则丢弃 */
        {
            s_cal.scale_q8 = (int32_t)q8;
            s_cal.magic    = WEIGH_CAL_MAGIC;
            s_ready        = 1;
            s_req_done     = 1;
            s_cal_state    = WEIGH_CAL_OK;
        }
        else
        {
            /* 比例非法：保留原校准值，状态置失败提示重试 */
            s_cal_state = WEIGH_CAL_FAIL;
        }
    }
    s_req = 0;
    s_req_ok = 0;
    s_req_chk = 0;
    s_req_cnt = 0;
    s_track_cnt = 0; /* 零点/比例刚变化，重新计稳定时间 */
    stable_reset(slow_raw);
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
    s_slow_idx = 0;
    s_slow_filled = 0;
    s_slow_sum = 0;
    s_slow_raw = 0;
    s_jump_cnt = 0;
    s_last_frame = 0;
    s_req = 0;
    s_req_done = 0;
    s_req_ref = 0;
    s_req_prev = 0;
    s_req_wait = 0;
    s_req_chk = 0;
    s_req_ok = 0;
    s_req_cnt = 0;
    s_cal_state = WEIGH_CAL_IDLE;
    s_self_test = 0;
    s_frame_ok = 0;
    s_no_frame_cnt = 0;
    s_sat_cnt = 0;
    s_stable = 0;
    s_stable_ok = 0;
    s_stable_chk = 0;
    s_stable_prev = 0;
    s_settled = 0;
    s_settle_cnt = 0;
    s_cal = (weigh_cal_t){0};
    s_ready = 0;
    s_zero_valid = 0;
    s_track_cnt = 0;
    s_track_enable = 0;

    if (cal && cal->magic == WEIGH_CAL_MAGIC && cal->scale_q8 != 0)
    {
        s_cal = *cal;
        s_ready = 1;
        s_zero_valid = 1; /* Flash 中已有零点 */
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

    /* 上电自检结果：SPI 调用失败、GAIN 回读、写读通路校验；仅记录标志不阻塞启动 */
    if (g_weigh_err != 0)                          s_self_test |= WEIGH_ST_SPI_ERR;
    if (g_weigh_chk[4] != 0x02000000U)             s_self_test |= WEIGH_ST_GAIN;
    if (g_weigh_chk[6] != 0x12345678U)             s_self_test |= WEIGH_ST_TARG;
}

void weigh_cs_idle(void)
{
    /* CS# 空闲高电平，安全关断/复位时保证称重 ADC 未被选中 */
    HAL_GPIO_WritePin(BOARD_ADC_PORT, BOARD_ADC_CS_PIN, GPIO_PIN_SET);
}

int32_t weigh_read_raw(void)
{
    int32_t raw = cs5551_read_frame();

    /* 50 Hz 码率下 20 ms 才出一帧，而任务 10 ms 读一次，转换期间 SDO 为高阻、
     * 被 R27 下拉读成 0；另外满幅饱和帧也判无效：丢弃并监控连续无帧超时 */
    if (!frame_is_valid(raw))
    {
        if (raw != 0) s_sat_cnt++;
        if (s_no_frame_cnt < 0xFFFFU) s_no_frame_cnt++;
        if (s_no_frame_cnt > WEIGH_NO_FRAME_MAX) s_frame_ok = 0;
        return s_last_raw;
    }
    s_no_frame_cnt = 0;
    s_frame_ok = 1;

    if (s_filled < WEIGH_FILTER_M)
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
    s_idx = (uint8_t)((s_idx + 1) % WEIGH_FILTER_M);

    s_last_raw = ring_trimmed_avg(s_buf, s_filled, s_sum);

    /* 显示用慢滤波：单帧尖峰直接丢弃不写入窗口；连续越界才判定为真实装卸并重置，
     * 稳态下用去极值滑动平均压噪声 */
    if (s_slow_filled == 0)
    {
        for (uint8_t i = 0; i < WEIGH_SLOW_M; i++) s_slow_buf[i] = raw;
        s_slow_sum    = (int64_t)raw * WEIGH_SLOW_M;
        s_slow_filled = WEIGH_SLOW_M;
        s_slow_idx    = 0;
        s_jump_cnt    = 0;
        s_track_cnt   = 0;
        stable_reset(raw);
    }
    else
    {
        int32_t diff = raw - s_slow_raw;
        int32_t step = (diff >= 0) ? diff : -diff;

        if (step > WEIGH_SLOW_JUMP)
        {
            /* 越界帧先计数，未达到确认次数前丢弃，避免单帧尖峰拉偏整窗 */
            if (++s_jump_cnt >= WEIGH_SLOW_JUMP_CONFIRM)
            {
                for (uint8_t i = 0; i < WEIGH_SLOW_M; i++) s_slow_buf[i] = raw;
                s_slow_sum    = (int64_t)raw * WEIGH_SLOW_M;
                s_slow_filled = WEIGH_SLOW_M;
                s_slow_idx    = 0;
                s_jump_cnt    = 0;
                s_track_cnt   = 0; /* 大跳变后重新计时，避免把装卸瞬间当稳态 */
                stable_reset(raw);
            }
        }
        else
        {
            s_jump_cnt = 0;
            s_slow_sum += raw - s_slow_buf[s_slow_idx]; /* 减去被覆盖的旧值 */
            s_slow_buf[s_slow_idx] = raw;
            s_slow_idx = (uint8_t)((s_slow_idx + 1) % WEIGH_SLOW_M);
        }
    }
    s_slow_raw = ring_trimmed_avg(s_slow_buf, s_slow_filled, s_slow_sum);

    /* 未标定且尚无零点：滤波填满后以上电读数作临时零点，避免显示巨大偏置 */
    if (!s_zero_valid && s_filled >= WEIGH_FILTER_N)
    {
        s_cal.zero = s_last_raw;
        s_zero_valid = 1;
    }

    /* 连续稳定判据（对外 WF_STABLE，供校准/定值/放料判断） */
    stable_process(s_slow_raw);

    /* 去皮/标定请求：先等待读数稳定，再采样去极值平均 */
    if (s_req) request_process(raw, s_slow_raw);

    /* 空载自动跟踪零点：已标定、无校准请求且取零延时结束后生效 */
    if (s_ready && s_track_enable && !s_req)
    {
        if (s_settle_cnt > 0U)
        {
            s_settle_cnt--; /* 取零值延时倒计时 */
            s_track_cnt = 0;
        }
        else
        {
            zero_track(s_slow_raw);
        }
    }

    return s_last_raw;
}

/* 原始码 → 0.01 g 有符号重量（含重量补偿）；未标定时用临时比例 */
static int32_t raw_to_centi(int32_t raw)
{
    if (s_filled == 0) return 0;

    int32_t scale_q8 = s_ready ? s_cal.scale_q8 : (int32_t)WEIGH_DEFAULT_SCALE_Q8;

    /* (raw - zero) / scale_per_gram × 100 → 0.01 g；Q8 比例，int64 防溢出 */
    int64_t delta = (int64_t)raw - (int64_t)s_cal.zero;
    int64_t g001  = (delta * 100 * 256) / scale_q8;
    g001 += s_comp_centi; /* 重量补偿（0.01 g 域） */

    if (g001 > 2147483647LL) g001 = 2147483647LL;
    if (g001 < -2147483647LL) g001 = -2147483647LL;
    return (int32_t)g001;
}

/* 0.01 g → 0.1 g 四舍五入并饱和到 int16 */
static int16_t centi_to_g01(int32_t centi)
{
    int32_t g01 = (centi >= 0) ? (centi + 5) / 10 : (centi - 5) / 10;

    if (g01 > 32767)  g01 = 32767;
    if (g01 < -32767) g01 = -32767;
    return (int16_t)g01;
}

int16_t weigh_grams(void)
{
    int16_t v = centi_to_g01(raw_to_centi(s_last_raw)); /* 快滤波，兼容旧 HMI */
    return (v < 0) ? 0 : v; /* 空载噪声负值按 0 显示 */
}

int16_t weigh_grams_signed(void)
{
    return centi_to_g01(raw_to_centi(s_last_raw)); /* 有符号，供状态机判定 */
}

int32_t weigh_centi_grams(void)
{
    return raw_to_centi(s_last_raw); /* 0.01 g 高精度，含补偿 */
}

int16_t weigh_grams_stable(void)
{
    /* 慢滤波：供 HMI 显示；负值按 0 处理保持旧行为 */
    int16_t v = centi_to_g01(raw_to_centi(s_slow_filled ? s_slow_raw : s_last_raw));
    return (v < 0) ? 0 : v;
}

uint8_t weigh_ready(void)
{
    return s_ready;
}

uint16_t weigh_flags(void)
{
    uint16_t f = 0;

    if (s_stable)      f |= WF_STABLE;
    if (s_zero_valid)  f |= WF_ZERO_VALID;
    if (s_settled)     f |= WF_SETTLED;
    if (s_ready)       f |= WF_CALIBRATED;
    if (s_frame_ok)    f |= WF_FRAME_OK;
    if (s_req)         f |= WF_CAL_BUSY;
    if (s_ready && s_track_enable && !s_req && s_settle_cnt == 0U) f |= WF_TRACKING;

    /* 空秤判定：零点有效且慢滤波偏差在 ±1 g 内 */
    if (s_zero_valid && s_slow_filled > 0U)
    {
        int32_t per_g = (s_cal.scale_q8 > 0) ? (s_cal.scale_q8 / 256)
                                             : (int32_t)(WEIGH_DEFAULT_SCALE_Q8 / 256);
        int32_t diff  = s_slow_raw - s_cal.zero;
        if (diff <= per_g && diff >= -per_g) f |= WF_EMPTY;
    }
    return f;
}

uint8_t weigh_cal_state(void)
{
    return s_cal_state;
}

uint8_t weigh_self_test(void)
{
    uint8_t st = s_self_test;

    if (!s_frame_ok && (s_no_frame_cnt > WEIGH_NO_FRAME_MAX)) st |= WEIGH_ST_NO_FRAME;
    if (s_sat_cnt > 0U)                                       st |= WEIGH_ST_SAT;
    return st;
}

void weigh_set_compensation(int16_t comp_centi)
{
    s_comp_centi = comp_centi;
}

void weigh_settled_set(uint8_t on)
{
    s_settled = on ? 1 : 0;
}

void weigh_zero_track_set(uint8_t enable)
{
    if (enable)
    {
        if (!s_track_enable)
        {
            /* 由关到开：按参数中的取零值延时换算有效帧数，先稳定再跟踪 */
            uint16_t frames = (uint16_t)((s_settle_ms + WEIGH_SETTLE_FRAME_MS - 1U) /
                                         WEIGH_SETTLE_FRAME_MS);
            s_settle_cnt = frames;
            s_track_cnt = 0;
        }
        s_track_enable = 1;
    }
    else
    {
        s_track_enable = 0;
        s_track_cnt = 0;
        s_settle_cnt = 0;
    }
}

void weigh_zero_settle_set(uint16_t ms)
{
    s_settle_ms = ms;
}

void weigh_tare(void)
{
    if (s_req) return; /* 上一次去皮/标定未结束时拒绝重复请求 */

    /* 延迟执行：等待读数稳定后采样去极值平均，再更新零点 */
    s_req_prev = s_slow_raw;
    s_req_wait = 0;
    s_req_chk = 0;
    s_req_ok = 0;
    s_req_cnt = 0;
    s_track_cnt = 0;
    s_cal_state = WEIGH_CAL_WAIT_ZERO;
    s_req     = 1;
}

void weigh_calibrate(uint16_t ref_g01)
{
    if (ref_g01 == 0) return;
    if (s_req) return; /* 校准进行中拒绝重复请求 */

    /* 延迟执行：等待读数稳定后采样去极值平均，再算比例 */
    s_req_ref = ref_g01;
    s_req_prev = s_slow_raw;
    s_req_wait = 0;
    s_req_chk = 0;
    s_req_ok = 0;
    s_req_cnt = 0;
    s_track_cnt = 0;
    s_cal_state = WEIGH_CAL_WAIT_SPAN;
    s_req     = 2;
}

void weigh_cal_cancel(void)
{
    /* 取消未完成的请求：不改动已保存的零点/比例 */
    s_req = 0;
    s_req_ok = 0;
    s_req_chk = 0;
    s_req_cnt = 0;
    s_cal_state = WEIGH_CAL_IDLE;
}

uint8_t weigh_apply_done(void)
{
    if (!s_req_done) return 0;
    s_req_done = 0;
    return 1;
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
