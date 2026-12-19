/**
 * @file  modbus.h
 * @brief Modbus RTU 从站（USART2 / RS-232，115200-8-N-1）
 *
 * 通信对象：威纶通 HMI 作为 Modbus 主站，本机为从站。
 * 注意：Modbus 运行期间禁止调用 uart_puts/printf，否则会插入字节破坏报文帧。
 *
 * 分层说明：本模块属 mid/ 中间件层，不依赖 app 业务代码。
 * 业务参数读写通过 modbus_register_params() 由 app/params 层注入钩子。
 */
#ifndef __MODBUS_H
#define __MODBUS_H

#include "main.h"

/* 从站地址（1~247） */
#define MODBUS_SLAVE_ADDR 1U

/**
 * @brief 参数区回调钩子（app/params 层注册）
 *
 * modbus 是纯协议栈，不知道业务参数的存储形式；业务层实现这 5 个回调，
 * 在 modbus_init() 之前通过 modbus_register_params() 注入。
 */
typedef struct
{
    uint8_t  (*is_dirty)(void);                 /**< 参数未保存 → 状态字 bit4 */
    uint8_t  (*do_save)(void);                  /**< 保存参数，返回 0=成功；命令线圈 7 */
    void     (*do_restore_default)(void);       /**< 恢复默认；命令线圈 8 */
    uint16_t (*param_read)(uint16_t addr);       /**< 读参数寄存器 0~6 */
    uint8_t  (*param_write)(uint16_t addr, uint16_t val); /**< 写参数寄存器，返回 0=OK */
} mb_params_hooks_t;

void modbus_register_params(const mb_params_hooks_t *h);

/* 必须在 osKernelInitialize() 之后调用（启动接收中断 + 创建 Modbus 任务） */
void modbus_init(void);

#endif /* __MODBUS_H */
