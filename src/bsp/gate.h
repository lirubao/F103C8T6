/**
 * @file  gate.h
 * @brief 气动/电机门控驱动（TC118S + S8550 反相，低有效）
 *
 * 对应《引脚分布文档》§3.3：
 *   振门 J10 ← PA8/PA9  → 本板用作「称斗门」（放料门）
 *   抖门 J9  ← PA10/PA11 → 本板用作「集料/下料通道门」
 */
#ifndef __GATE_H
#define __GATE_H

#include <stdint.h>

typedef enum
{
    GATE_BUCKET  = 0, /* 称斗门：振门 PA8/PA9 */
    GATE_COLLECT = 1, /* 集料/下料通道门：抖门 PA10/PA11 */
} gate_id_t;

void gate_init(void);                       /* 两门均关闭（上电安全态）*/
void gate_set(gate_id_t id, uint8_t open);  /* 1 = 开门动作，0 = 关闭 */

#endif /* __GATE_H */
