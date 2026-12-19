/**
 * @file  params.h
 * @brief 工艺参数（HMI 可写、可掉电保存）
 *
 * 存储位置：Flash 最后一页 0x0800FC00（1 KB）。固件当前约 15 KB，远小于 63 KB，
 * 不会与参数区重叠；若将来固件逼近 63 KB，需同步修改链接脚本保留该页。
 */
#ifndef __PARAMS_H
#define __PARAMS_H

#include <stdint.h>

/* 参数单位：重量 0.1 g；占空比 ‰；速度 脉冲/s */
typedef struct
{
    uint16_t target_weight; /* 目标重量 */
    uint16_t tol_up;        /* 上容差 */
    uint16_t tol_down;      /* 下容差 */
    uint16_t pwm_main;      /* 主振占空比 0~1000 */
    uint16_t pwm_sub;       /* 副振占空比 0~1000 */
    uint16_t step_speed;    /* 步进速度 */
    uint16_t step_jog;      /* 点动步数 */
} params_t;

extern params_t g_params;      /* 运行副本，Modbus 直接读写该结构 */
extern uint8_t  g_params_dirty; /* 1 = 已修改但未保存到 Flash */

void    params_init(void);            /* 总入口：加载 + 向 Modbus 注册钩子 */
void    params_load(void);            /* 上电加载；校验失败则取默认值 */
uint8_t params_save(void);            /* 0 = 保存成功，1 = 失败 */
void    params_restore_default(void); /* 恢复出厂默认（仅 RAM，需再保存） */
void    params_clamp(void);           /* 按量程钳制越界值 */

#endif /* __PARAMS_H */
