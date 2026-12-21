#ifndef ADC_FB_H
#define ADC_FB_H

#include <stdint.h>

/**
 * @brief 反馈电压采样（ADC1，PA4~PA7）
 *
 * 通道映射（依据《引脚分布文档.md》）：
 *   0 PA4 / ADC_IN4 振门反馈
 *   1 PA5 / ADC_IN5 抖门反馈
 *   2 PA6 / ADC_IN6 副振反馈
 *   3 PA7 / ADC_IN7 主振反馈
 *
 * 用途：门与振动输出的对管/驱动是否真的动作、是否断线。分压比与阈值
 * 与硬件相关，需实测确认后才能定死判定门限。
 *
 * 注意：ADC1 外设未由 CubeMX 生成（.ioc 里 PA4~PA7 只是模拟输入），
 * 本模块自行完成 GPIO、ADC 时钟与校准。若日后用 CubeMX 重新生成工程，
 * 需在 .ioc 中补上 ADC1，否则 HAL_ADC_MODULE_ENABLED 会被改回注释。
 */
typedef enum
{
    ADC_FB_GATE_MAIN = 0, /* 振门 */
    ADC_FB_GATE_SUB  = 1, /* 抖门 */
    ADC_FB_VIB_SUB   = 2, /* 副振 */
    ADC_FB_VIB_MAIN  = 3, /* 主振 */
    ADC_FB_NUM       = 4
} adc_fb_ch_t;

/** 初始化 ADC1：12MHz（PCLK2/6）、右对齐、软件触发、71.5 周期采样、自校准 */
void adc_fb_init(void);

/** 采样 4 个通道并做去极值滤波，建议 10ms 周期调用 */
void adc_fb_poll(void);

/**
 * @brief 取滤波后的电压
 * @param ch 通道号
 * @return 毫伏值；通道非法返回 0
 */
uint16_t adc_fb_mv(uint8_t ch);

/**
 * @brief 断线判断：电压低于门限视为未接
 * @param ch 通道号
 * @param mv_th 门限（毫伏），建议先实测再加
 * @return 1 = 疑似断线
 */
uint8_t adc_fb_is_open(uint8_t ch, uint16_t mv_th);

#endif /* ADC_FB_H */
