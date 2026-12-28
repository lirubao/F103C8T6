/**
 * @file  params.h
 * @brief 工艺参数（HMI 可写、可掉电保存）
 *
 * 存储：末 8 页 Flash 中前 2 页做系统参数双备份（0x0800E000/0x0800E400），
 * 每条记录带 magic、结构版本、序号 seq、负载长度与 CRC16；写入时擦写另一
 * 备份并读回校验，失败保留旧备份。首次升级可从旧单页 0x0800FC00 迁移。
 *
 * 运行副本 params_t 前 13 项仍对应旧 Modbus 4x0~12，保持 HMI 兼容。
 * 同记录还保存 device_type、当前配方号、串口配置、通信故障策略等扩展字段。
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

extern params_t g_params;       /* 运行副本，Modbus 直接读写该结构 */
extern uint8_t  g_params_dirty; /* 1 = 已修改但未保存到 Flash */

void    params_init(void);            /* 总入口：加载 + 注册 Modbus 钩子 */
void    params_load(void);            /* 上电加载；校验失败则取默认值 */
uint8_t params_save(void);            /* 0 = 保存成功，1 = 失败 */
void    params_restore_default(void); /* 恢复出厂默认（仅 RAM，需再保存） */
void    params_clamp(void);           /* 按量程钳制越界值 */

/* 称重校准值：与工艺参数同记录保存 */
const weigh_cal_t *params_cal_get(void);
void params_cal_update(const weigh_cal_t *cal); /* 立即写 Flash */

/* 扩展持久化字段访问器（后续阶段 Modbus/模式管理使用） */
uint16_t params_device_type(void);
void     params_set_device_type(uint16_t type);      /* 0=多头 1=螺旋 */
uint16_t params_current_recipe(void);
void     params_set_current_recipe(uint16_t idx);
uint16_t params_serial_cfg(void);
void     params_set_serial_cfg(uint16_t cfg);
uint16_t params_comm_policy(void);
void     params_set_comm_policy(uint16_t policy);
uint16_t params_comm_timeout_ms(void);
void     params_set_comm_timeout_ms(uint16_t ms);

#endif /* __PARAMS_H */
