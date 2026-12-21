#include "adc_fb.h"
#include "stm32f1xx_hal.h"

#define ADC_FB_GPIO_PORT   GPIOA
#define ADC_FB_PIN_MASK    (GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_6 | GPIO_PIN_7)

#define ADC_FB_FILTER_N    8      /* 去极值窗口：8 次去掉最大最小取平均 */
#define ADC_FB_VREF_MV     3300   /* 参考电压：VDDA = 3.3V */

static const uint32_t s_chan[ADC_FB_NUM] = {
    ADC_CHANNEL_4, ADC_CHANNEL_5, ADC_CHANNEL_6, ADC_CHANNEL_7
};

static ADC_HandleTypeDef s_adc;
static uint16_t s_buf[ADC_FB_NUM][ADC_FB_FILTER_N]; /* 原始采样环形窗 */
static uint8_t  s_pos;                              /* 写指针，各通道共用 */
static uint8_t  s_filled;                           /* 已填样本数，上限 FILTER_N */
static uint16_t s_mv[ADC_FB_NUM];                   /* 滤波结果 */

void adc_fb_init(void)
{
    GPIO_InitTypeDef g = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_ADC1_CLK_ENABLE();

    /* PA4~PA7 为模拟输入，关闭数字通路减少漏电与干扰 */
    g.Pin  = ADC_FB_PIN_MASK;
    g.Mode = GPIO_MODE_ANALOG;
    HAL_GPIO_Init(ADC_FB_GPIO_PORT, &g);

    /* ADC 时钟不得超过 14MHz，PCLK2=72MHz 取 6 分频 = 12MHz */
    __HAL_RCC_ADC_CONFIG(RCC_ADCPCLK2_DIV6);

    s_adc.Instance                   = ADC1;
    s_adc.Init.ScanConvMode          = ADC_SCAN_DISABLE;  /* 单通道轮询，逐通道切换 */
    s_adc.Init.ContinuousConvMode    = DISABLE;
    s_adc.Init.DiscontinuousConvMode = DISABLE;
    s_adc.Init.ExternalTrigConv      = ADC_SOFTWARE_START;
    s_adc.Init.DataAlign             = ADC_DATAALIGN_RIGHT;
    s_adc.Init.NbrOfConversion       = 1;
    HAL_ADC_Init(&s_adc);

    HAL_ADCEx_Calibration_Start(&s_adc); /* 上电自校准，消除零点偏差 */

    s_pos = 0;
    s_filled = 0;
    for (uint8_t i = 0; i < ADC_FB_NUM; i++) s_mv[i] = 0;
}

/** 单通道采样一次原始码（0~4095） */
static uint16_t read_once(uint32_t chan)
{
    ADC_ChannelConfTypeDef c = {0};

    c.Channel      = chan;
    c.Rank         = ADC_REGULAR_RANK_1;
    c.SamplingTime = ADC_SAMPLETIME_71CYCLES_5; /* 高阻分压需要较长采样时间 */
    if (HAL_ADC_ConfigChannel(&s_adc, &c) != HAL_OK) return 0;

    if (HAL_ADC_Start(&s_adc) != HAL_OK) return 0;
    if (HAL_ADC_PollForConversion(&s_adc, 5) != HAL_OK)
    {
        HAL_ADC_Stop(&s_adc);
        return 0;
    }
    uint16_t v = (uint16_t)HAL_ADC_GetValue(&s_adc);
    HAL_ADC_Stop(&s_adc);
    return v;
}

/** 去极值平均：窗口填满后去掉一个最大、一个最小再平均，抗单点尖峰 */
static uint16_t filter(const uint16_t *buf, uint8_t n)
{
    uint16_t v[ADC_FB_FILTER_N];
    uint16_t sum = 0;
    uint8_t max_i = 0, min_i = 0;

    for (uint8_t i = 0; i < n; i++) v[i] = buf[i];
    for (uint8_t i = 1; i < n; i++)
    {
        if (v[i] > v[max_i]) max_i = i;
        if (v[i] < v[min_i]) min_i = i;
    }
    for (uint8_t i = 0; i < n; i++)
    {
        if (i == max_i || i == min_i) continue;
        sum = (uint16_t)(sum + v[i]);
    }
    return (uint16_t)(sum / (uint16_t)(n - 2));
}

void adc_fb_poll(void)
{
    for (uint8_t i = 0; i < ADC_FB_NUM; i++)
    {
        s_buf[i][s_pos] = read_once(s_chan[i]);
    }

    s_pos = (uint8_t)((s_pos + 1) % ADC_FB_FILTER_N);
    if (s_filled < ADC_FB_FILTER_N) s_filled++;

    if (s_filled < 3) return; /* 样本太少时不做滤波，避免上电误报 */

    for (uint8_t i = 0; i < ADC_FB_NUM; i++)
    {
        uint16_t code = filter(s_buf[i], s_filled);
        s_mv[i] = (uint16_t)((uint32_t)code * ADC_FB_VREF_MV / 4095U);
    }
}

uint16_t adc_fb_mv(uint8_t ch)
{
    return (ch < ADC_FB_NUM) ? s_mv[ch] : 0;
}

uint8_t adc_fb_is_open(uint8_t ch, uint16_t mv_th)
{
    if (ch >= ADC_FB_NUM) return 0;
    return (uint8_t)((s_mv[ch] < mv_th) ? 1U : 0U);
}
