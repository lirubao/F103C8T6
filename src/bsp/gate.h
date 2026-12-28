/**
 * @file  gate.h
 * @brief 气动/电机门控与执行器输出驱动（PA8~PA11，PNP/TC118S 反相，低有效）
 *
 * 多头模式：振门（称斗门）PA8/PA9，抖门（集料门）PA10/PA11；
 * 螺旋模式：PA8~PA11 复用为夹袋/松袋/卸料/供料（提案，需实测确认）。
 * 所有输出默认高电平=关闭，上电/停机时必须保持安全态。
 */
#ifndef __GATE_H
#define __GATE_H

#include <stdint.h>

typedef enum
{
    GATE_BUCKET  = 0, /* 称斗门：振门 PA8/PA9 */
    GATE_COLLECT = 1, /* 集料/下料通道门：抖门 PA10/PA11 */
} gate_id_t;

typedef enum
{
    SCREW_OUT_CLAMP   = 0, /* 夹袋：PA8（提案） */
    SCREW_OUT_RELEASE = 1, /* 松袋：PA9（提案） */
    SCREW_OUT_UNLOAD  = 2, /* 卸料：PA10（提案） */
    SCREW_OUT_FEED    = 3, /* 供料：PA11（提案） */
    SCREW_OUT_NUM     = 4
} screw_out_t;

void gate_init(void);                              /* 全部输出置安全态（关） */
void gate_set(gate_id_t id, uint8_t open);         /* 多头门：1=动作，0=关 */
void gate_all_off(void);                           /* PA8~PA11 全部置安全电平 */

void screw_out_set(screw_out_t out, uint8_t on);   /* 螺旋执行器输出 */
void screw_out_all_off(void);                      /* 螺旋输出全部关闭 */

uint8_t gate_is_all_off(void);                     /* 1=PA8~PA11 均处于关闭电平 */

#endif /* __GATE_H */
