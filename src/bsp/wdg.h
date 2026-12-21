#ifndef WDG_H
#define WDG_H

#include <stdint.h>

/**
 * @brief 独立看门狗 IWDG（LSI 40kHz / 64 = 625Hz，重装 1250 → 约 2s）
 *
 * 调试期默认关闭（WDG_ENABLE = 0），因为 IWDG 一旦启动无法停止，
 * 打断点或烧录时会导致反复复位。量产或长时间无人值守时置 1。
 */
#define WDG_ENABLE   0
#define WDG_TIMEOUT_MS 2000

void wdg_init(void);

/** 喂狗：需在各任务心跳处调用；未启用时为空操作 */
void wdg_feed(void);

#endif /* WDG_H */
