/**
 * @file  mode.h
 * @brief 双工艺模式管理：device_type 存储、扩展 Modbus 寄存器与命令分发
 *
 * 第 3 阶段完成协议层扩展；模式 0 由 mode_multihead.c 承接，模式 1 由
 * mode_screw.c 承接，head.c 保留采样任务与旧接口转发。
 */
#ifndef __MODE_H
#define __MODE_H

#include <stdint.h>

void mode_init(void);          /* 初始化模式数据与扩展寄存器钩子（params_init 后调用） */
uint16_t mode_device_type(void); /* 当前生效的 device_type：0=多头 1=螺旋 */

/* 多头参数/节点/配方运行副本访问器（供 mode_multihead/can_node 写入与持久化） */
uint16_t mode_mh_param_get(uint16_t off);
void     mode_mh_param_set(uint16_t off, uint16_t val);
uint16_t mode_node_reg_get(uint16_t idx);
void     mode_node_reg_set(uint16_t idx, uint16_t val);
uint16_t mode_mh_recipe_get(uint16_t idx);
void     mode_mh_recipe_set(uint16_t idx, uint16_t val);

/* 螺旋参数/20 组配方运行副本访问器（供 mode_screw 读写与持久化） */
uint16_t mode_sc_param_get(uint16_t off);
void     mode_sc_param_set(uint16_t off, uint16_t val);
uint16_t mode_sc_recipe_get(uint16_t idx);
void     mode_sc_recipe_set(uint16_t idx, uint16_t val);

uint16_t mode_target_head(void);
uint16_t mode_target_group(void);

#endif /* __MODE_H */
