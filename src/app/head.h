/**
 * @file  head.h
 * @brief 旧 Modbus 动作兼容层与采样任务入口
 *
 * 多头分装状态机已迁移到 mode_multihead.c，本模块只保留对外旧接口转发、
 * 10ms 称重/拨码/光耦/ADC/看门狗采样任务，以及按 device_type 分发到工艺层。
 */
#ifndef __HEAD_H
#define __HEAD_H

#include <stdint.h>

void head_init(void);      /* 门/步进初始化 + 注册状态 + 创建任务 */
void head_start(void);     /* 启动自动分装（命令线圈 3）*/
void head_stop(void);
void head_force_stop(void);      /* 停止并关闭输出（命令线圈 4）*/
void head_reset(void);     /* 清报警并停止（命令线圈 5）*/
void head_discharge(void); /* 手动放料一次（命令线圈 9）*/
uint16_t head_status(void);/* 业务状态位，供 Modbus 状态字合并 */

#endif /* __HEAD_H */
