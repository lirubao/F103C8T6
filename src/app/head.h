/**
 * @file  head.h
 * @brief 单个称头分装流程（app 层业务状态机）
 *
 * 依据《多头称说明书 V2.52》的单头工作流程：
 *   快加 → 中加 → 慢加（减速）→ 到料待放 → 收到放料请求 YX → 开称斗门放料
 *   → 关门稳定 → 包数 +1 → 进入下一循环
 *
 * 输入：PC13 光耦（YX 放料请求，低有效，闭合有效）
 * 输出：主振/副振 PWM、称斗门（振门 PA8/PA9）、集料门（抖门 PA10/PA11）、蜂鸣器
 *
 * 注意：称重芯片 CS5551 驱动尚未接入，重量判定暂用固定时长降级，见 head.c 中 TODO。
 */
#ifndef __HEAD_H
#define __HEAD_H

#include <stdint.h>

void head_init(void);      /* 门/步进初始化 + 注册状态 + 创建任务 */
void head_start(void);     /* 启动自动分装（命令线圈 3）*/
void head_stop(void);      /* 停止并关闭输出（命令线圈 4）*/
void head_reset(void);     /* 清报警并停止（命令线圈 5）*/
void head_discharge(void); /* 手动放料一次（命令线圈 9）*/
uint16_t head_status(void);/* 业务状态位，供 Modbus 状态字合并 */

#endif /* __HEAD_H */
