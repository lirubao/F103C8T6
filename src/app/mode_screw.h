/**
 * @file  mode_screw.h
 * @brief 模式 1：螺旋旋转计量式包装机工艺层
 *
 * 状态：停止/稳定/零点/定值/夹袋/供料/搅拌/卸料；支持定量(脉冲三段)与称重两种模式。
 */
#ifndef __MODE_SCREW_H
#define __MODE_SCREW_H

#include <stdint.h>

void mode_screw_init(void);         /* 加载螺旋参数/20 组配方 Flash */
void mode_screw_mode_changed(void); /* 切换 device_type 后调用 */
void mode_screw_on_defaults(void);  /* 恢复默认参数后调用 */
void mode_screw_tick(void);         /* 10 ms 节拍状态机 */

uint8_t mode_screw_start(void);       /* 启动，返回 MB_RES_* 结果码 */
void mode_screw_stop(void);           /* 停止 */
void mode_screw_force_stop(void);     /* 强制停止并关输出（急停/切模式/断线） */
void mode_screw_reset(void);          /* 清报警并停止 */
void mode_screw_clear_material(void); /* 清料（慢速供料 5s） */
uint8_t mode_screw_save_flash(void);  /* 0=成功 1=失败：保存螺旋参数与配方 */
uint8_t mode_screw_set_confirm(void); /* 设定确认：保存系统参数+螺旋参数/配方 */

void mode_screw_feed_toggle(void);                         /* 0x58 供料使能/暂停 */
void mode_screw_stir_toggle(void);                         /* 0x59 手动搅拌启/停 */
void mode_screw_manual_clamp(void);                        /* 0x5B 手动夹袋（停机态切换） */
void mode_screw_manual_release(void);                      /* 0x5C 手动松袋（停机态切换） */
void mode_screw_manual_unload(void);                       /* 0x5D 手动卸料（停机态切换） */
void mode_screw_autofeed_toggle(void);                     /* 0x5E 自动供料启/停 */
void mode_screw_param_written(uint16_t off, uint16_t val); /* 参数写入联动 */

uint16_t mode_screw_status(void); /* 供 Modbus 合并的状态位 ST_* */
uint8_t mode_screw_is_idle(void);
uint8_t mode_screw_read_sc(uint16_t off, uint16_t *val); /* 动态只读寄存器 */

#endif /* __MODE_SCREW_H */
