/**
 * @file  mode_multihead.h
 * @brief 模式 0：多头定量分装机工艺层（单头运行 + CAN 多节点协调）
 */
#ifndef __MODE_MULTIHEAD_H
#define __MODE_MULTIHEAD_H

#include <stdint.h>

void mode_multihead_init(void);                      /* 加载多头参数/配方 Flash + 初始化 CAN */
void mode_multihead_sync_outputs(void);              /* 参数变化后同步 PWM 频率/占空比 */
void mode_multihead_tick(void);                      /* 10 ms 节拍：状态机 + CAN 心跳/在线表 */
void mode_multihead_start(void);                     /* 启动（主机同时广播 CAN 启动） */
void mode_multihead_stop(void);                      /* 停止（受停止允许下料参数控制，主机广播停止） */
void mode_multihead_force_stop(void);                /* 强制停止并立即关输出（急停/切模式/断线） */
void mode_multihead_reset(void);                     /* 清报警/故障并停止 */
void mode_multihead_manual_discharge(void);          /* 停机态手动放料一次 */
void mode_multihead_clear_material(void);            /* 清料（按清料速度定时振动） */
void mode_multihead_discharge_single(uint16_t head); /* 单头放料 */
void mode_multihead_discharge_all(void);             /* 全部放料 */
void mode_multihead_discharge_group(uint16_t mask);  /* 编组放料 */
void mode_multihead_toggle(uint16_t cmd);            /* 0x53~0x57 开关命令 */

uint16_t mode_multihead_status(void); /* 供 Modbus 合并的状态位 ST_* */
uint8_t mode_multihead_is_idle(void);
uint8_t mode_multihead_read_mh(uint16_t off, uint16_t *val);   /* 动态只读寄存器 */
uint8_t mode_multihead_save_flash(void);                       /* 0=成功 1=失败：保存多头参数与配方 */
void mode_multihead_mode_changed(void);                        /* 切换 device_type 后调用 */
void mode_multihead_on_defaults(void);                         /* 恢复默认参数后调用 */
void mode_multihead_param_written(uint16_t off, uint16_t val); /* 多头参数写入后联动 */
uint16_t mode_multihead_select_group(uint8_t group);           /* 切换编组并返回掩码 */
uint8_t mode_multihead_can_online(void);
uint8_t mode_multihead_can_fault(void);

#endif /* __MODE_MULTIHEAD_H */
