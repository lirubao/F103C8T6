/**
 * @file  freertos_hooks.c
 * @brief FreeRTOS 静态内存回调（业务代码，放在 src/，避免被 CubeMX 覆盖）
 *
 * FreeRTOSConfig.h 中 configSUPPORT_STATIC_ALLOCATION = 1 且 configUSE_TIMERS = 1，
 * 内核启动时会要求应用为 Idle 任务和 Timer 任务提供静态 TCB / 栈缓冲区，
 * 不提供则链接阶段报 undefined reference。
 */
#include "FreeRTOS.h"
#include "task.h"

/* Idle 任务：栈深度用 configMINIMAL_STACK_SIZE（单位：字） */
static StaticTask_t s_idle_task_tcb;
static StackType_t  s_idle_task_stack[configMINIMAL_STACK_SIZE];

/* Timer 任务：仅 configUSE_TIMERS = 1 时存在该宏 */
static StaticTask_t s_timer_task_tcb;
static StackType_t  s_timer_task_stack[configTIMER_TASK_STACK_DEPTH];

void vApplicationGetIdleTaskMemory(StaticTask_t **ppxIdleTaskTCBBuffer,
                                   StackType_t **ppxIdleTaskStackBuffer,
                                   uint32_t *pulIdleTaskStackSize)
{
    *ppxIdleTaskTCBBuffer = &s_idle_task_tcb;
    *ppxIdleTaskStackBuffer = s_idle_task_stack;
    *pulIdleTaskStackSize = configMINIMAL_STACK_SIZE;
}

void vApplicationGetTimerTaskMemory(StaticTask_t **ppxTimerTaskTCBBuffer,
                                    StackType_t **ppxTimerTaskStackBuffer,
                                    uint32_t *pulTimerTaskStackSize)
{
    *ppxTimerTaskTCBBuffer = &s_timer_task_tcb;
    *ppxTimerTaskStackBuffer = s_timer_task_stack;
    *pulTimerTaskStackSize = configTIMER_TASK_STACK_DEPTH;
}
