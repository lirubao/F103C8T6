/**
 * @file  params.h
 * @brief 工艺参数（HMI 可写、可掉电保存）
 *
 * 参数项依据《多头称说明书 V2.52》的配方设置/主震幅微调/高级设置整理。
 * 字段顺序即 Modbus 保持寄存器 4x 地址 0~12 的顺序，全部 uint16、无填充。
 *
 * 存储位置：Flash 最后一页 0x0800FC00（1 KB）。固件约 17 KB，远小于 63 KB。
 */
#ifndef __PARAMS_H
#define __PARAMS_H

#include <stdint.h>
#include "weigh.h"

/* 单位：重量 0.1 g；占空比 ‰；时间 ms；速度 脉冲/s；补偿 0.01 g */
typedef struct
{
    uint16_t target_weight; /* 0  目标重量 */
    uint16_t tol_up;        /* 1  上偏重量（允收上限）*/
    uint16_t tol_down;      /* 2  下偏重量（允收下限）*/
    uint16_t decel_weight;  /* 3  减速重量：剩多少开始减速加料 */
    uint16_t pwm_main;      /* 4  主振快加振幅 */
    uint16_t pwm_main_mid;  /* 5  主振中加振幅（到减速点后）*/
    uint16_t pwm_main_slow; /* 6  主振慢加振幅（接近目标）*/
    uint16_t pwm_sub;       /* 7  补料（副振）振动强度 */
    uint16_t door_open_ms;  /* 8  称斗门开门时长 */
    uint16_t settle_ms;     /* 9  关门后稳定/取零延时 */
    uint16_t weight_comp;   /* 10 重量补偿（0.01 g）*/
    uint16_t step_speed;    /* 11 步进送料速度 */
    uint16_t step_jog;      /* 12 步进点动步数 */
} params_t;

#define PARAM_REG_NUM 13 /* 4x 参数区寄存器个数（地址 0~12）*/

extern params_t g_params;      /* 运行副本，Modbus 直接读写该结构 */
extern uint8_t  g_params_dirty; /* 1 = 已修改但未保存到 Flash */

void    params_init(void);            /* 总入口：加载 + 注册 Modbus 钩子 */
void    params_load(void);            /* 上电加载；校验失败则取默认值 */
uint8_t params_save(void);            /* 0 = 保存成功，1 = 失败 */
void    params_restore_default(void); /* 恢复出厂默认（仅 RAM，需再保存） */
void    params_clamp(void);           /* 按量程钳制越界值 */

/* 称重校准值：与工艺参数同页保存 */
const weigh_cal_t *params_cal_get(void);
void params_cal_update(const weigh_cal_t *cal); /* 立即写 Flash */

#endif /* __PARAMS_H */
