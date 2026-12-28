#include "dip.h"
#include "stm32f1xx_hal.h"

/* ── 拨码引脚映射（与《引脚分布文档.md》一致）──────────────── */
#define DIP_M_PORT      GPIOA
#define DIP_M_PIN       GPIO_PIN_15   /* 位1 主/从 */
#define DIP_E_PORT      GPIOB
#define DIP_E_PIN       GPIO_PIN_3    /* 位2 开/关 */
#define DIP_A3_PORT     GPIOB
#define DIP_A3_PIN      GPIO_PIN_4    /* 位3 地址 bit3（权重 8）*/
#define DIP_A2_PORT     GPIOB
#define DIP_A2_PIN      GPIO_PIN_5    /* 位4 地址 bit2（权重 4）*/
#define DIP_A1_PORT     GPIOA
#define DIP_A1_PIN      GPIO_PIN_12   /* 位5 地址 bit1（权重 2）*/
#define DIP_A0_PORT     GPIOC
#define DIP_A0_PIN      GPIO_PIN_15   /* 位6 地址 bit0（权重 1）*/

#define DIP_DEBOUNCE_N  3             /* 连续 3 次一致才认账（约 30ms）*/

/**
 * 主/从位极性：ON（接地）时该位读到 0。
 * 约定 ON = 主机，需实测核对；若现场相反，把下面改成 0 即可反转。
 */
#define DIP_MASTER_WHEN_ON  1

static uint8_t s_addr;      /* 0~15 */
static uint8_t s_master;    /* 1 = 主机 */
static uint8_t s_enabled;   /* 1 = 启用 */
static uint8_t s_raw;       /* 上次采样的原始位图 */
static uint8_t s_cnt;       /* 变化计数 */

/** 读一位并换算成“是否 ON”：ON 接地为 0，取反后 1 表示 ON */
static uint8_t is_on(GPIO_TypeDef *port, uint16_t pin)
{
    return (HAL_GPIO_ReadPin(port, pin) == GPIO_PIN_RESET) ? 1U : 0U;
}

/** 采样一次，打包成位图：b5=主/从 b4=启用 b3..b0=地址 */
static uint8_t sample_raw(void)
{
    uint8_t bits = 0;

    if (is_on(DIP_M_PORT, DIP_M_PIN))   bits |= 0x20;
    if (is_on(DIP_E_PORT, DIP_E_PIN))   bits |= 0x10;
    if (is_on(DIP_A3_PORT, DIP_A3_PIN)) bits |= 0x08;
    if (is_on(DIP_A2_PORT, DIP_A2_PIN)) bits |= 0x04;
    if (is_on(DIP_A1_PORT, DIP_A1_PIN)) bits |= 0x02;
    if (is_on(DIP_A0_PORT, DIP_A0_PIN)) bits |= 0x01;
    return bits;
}

/** 把位图解释成业务字段 */
static void apply_raw(uint8_t bits)
{
    /* 依据《板号调整说明(ON为0)》：ON=接地=0、OFF=上拉=1，
     * 位3=地址bit3(权重8)…位6=地址bit0(权重1)，故取反后低4位为地址值。
     * 对应表：称1=000000(位3~6全ON)→addr0；称16=001111→addr15。 */
    s_addr    = (uint8_t)((~bits) & 0x0F);
    s_enabled = (uint8_t)((bits & 0x10) ? 1U : 0U);
#if DIP_MASTER_WHEN_ON
    s_master = (uint8_t)((bits & 0x20) ? 1U : 0U);
#else
    s_master = (uint8_t)((bits & 0x20) ? 0U : 1U);
#endif
}

void dip_init(void)
{
    GPIO_InitTypeDef g = {0};

    /* PA15/PB3/PB4 复位后是 JTAG 功能，先关 JTAG 才能当普通 GPIO */
    __HAL_RCC_AFIO_CLK_ENABLE();
    __HAL_AFIO_REMAP_SWJ_NOJTAG();   /* SWJ_CFG = 010：保留 SWD */

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();

    g.Mode = GPIO_MODE_INPUT;
    g.Pull = GPIO_PULLUP;            /* 拨码 OFF 时靠上拉读 1 */
    g.Speed = GPIO_SPEED_FREQ_LOW;

    g.Pin = (uint16_t)(DIP_M_PIN | DIP_A1_PIN);
    HAL_GPIO_Init(GPIOA, &g);

    g.Pin = (uint16_t)(DIP_E_PIN | DIP_A3_PIN | DIP_A2_PIN);
    HAL_GPIO_Init(GPIOB, &g);

    g.Pin = DIP_A0_PIN;
    HAL_GPIO_Init(GPIOC, &g);

    s_raw = sample_raw();
    s_cnt = 0;
    apply_raw(s_raw);
}

uint8_t dip_poll(void)
{
    uint8_t bits  = sample_raw();
    uint8_t addr  = s_addr;
    uint8_t mast  = s_master;
    uint8_t en    = s_enabled;

    if (bits == s_raw)
    {
        s_cnt = 0;                   /* 抖动或稳定，计数清零 */
        return 0;
    }
    if (++s_cnt < DIP_DEBOUNCE_N) return 0;

    s_cnt = 0;
    s_raw = bits;
    apply_raw(bits);

    return (uint8_t)((addr != s_addr) || (mast != s_master) || (en != s_enabled));
}

uint8_t dip_addr(void)      { return s_addr; }
uint8_t dip_is_master(void) { return s_master; }
uint8_t dip_enabled(void)   { return s_enabled; }
