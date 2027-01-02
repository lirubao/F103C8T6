/**
 * @file  modbus.h
 * @brief Modbus RTU 从站（USART2 / RS-232，115200-8-N-1）
 *
 * 通信对象：威纶通 HMI 作为 Modbus 主站，本机为从站。
 * 注意：Modbus 运行期间禁止调用 uart_puts/printf，否则会插入字节破坏报文帧。
 *
 * 分层说明：本模块属 mid/ 中间件层，不依赖 app 业务代码。
 * 业务动作与状态通过 modbus_register_params() / modbus_set_status() 由 app 层注入。
 */
#ifndef __MODBUS_H
#define __MODBUS_H

#include "main.h"

/* 从站地址（1~247） */
#define MODBUS_SLAVE_ADDR 1U

/* 状态字位定义（寄存器 4x16，app 层通过 modbus_set_status() 补充业务位）*/
#define ST_RUN (1u << 0)      /* 运行中 */
#define ST_READY (1u << 1)    /* 就绪（无报警且未运行）*/
#define ST_ALARM (1u << 2)    /* 有报警 */
#define ST_WEIGH_OK (1u << 3) /* 称重到位，等待放料请求 */
#define ST_DIRTY (1u << 4)    /* 参数已修改未保存 */
#define ST_PWM (1u << 5)      /* 振动输出中 */
#define ST_STEP (1u << 6)     /* 步进运行中 */
#define ST_DOOR (1u << 7)     /* 放料中（门打开）*/

/**
 * @brief 参数区与动作回调钩子（app 层注册）
 *
 * modbus 是纯协议栈，不知道业务参数的存储形式与动作实现；
 * 业务层实现这些回调，在 modbus_init() 之前通过 modbus_register_params() 注入。
 */
typedef struct
{
    uint8_t (*is_dirty)(void);                           /**< 参数未保存 → 状态字 bit4 */
    uint8_t (*do_save)(void);                            /**< 保存参数，返回 0=成功；命令线圈 7 */
    void (*do_restore_default)(void);                    /**< 恢复默认；命令线圈 8 */
    uint16_t (*param_read)(uint16_t addr);               /**< 读参数寄存器 0~12 */
    uint8_t (*param_write)(uint16_t addr, uint16_t val); /**< 写参数寄存器，返回 0=OK */
    uint8_t (*param_check)(uint16_t addr, uint16_t val); /**< 写前范围校验，返回 0=合法 */
} mb_params_hooks_t;

/* 命令动作钩子（app/head 层注册）*/
typedef struct
{
    void (*on_start)(void);                 /**< 命令线圈 3：启动分装 */
    void (*on_stop)(void);                  /**< 命令线圈 4：停止分装 */
    void (*on_reset)(void);                 /**< 命令线圈 5：复位报警 */
    void (*on_discharge)(void);             /**< 命令线圈 9：手动放料一次 */
    void (*on_tare)(void);                  /**< 命令线圈 10：去皮（当前重量作零点）*/
    void (*on_calibrate)(uint16_t ref_g01); /**< 命令线圈 11：按 4x13 砝码重量标定 */
} mb_actions_t;

void modbus_register_params(const mb_params_hooks_t *h);
void modbus_register_actions(const mb_actions_t *a);

/* 业务状态位回调（返回 ST_* 组合，可为 NULL）*/
void modbus_set_status(uint16_t (*fn)(void));

/* 累计包数 +1（app 层放料完成时调用）*/
void modbus_count_inc(void);

/* 更新当前重量（0.1 g，app 层周期调用）*/
void modbus_weight_set(uint16_t weight);

/* 诊断原始码：raw_hi/raw_lo 对应最近一帧的 4 个字节（4x21/4x22）*/
void modbus_dbg_set(uint16_t word0, uint16_t word1);

/* 必须在 osKernelInitialize() 之后调用（启动接收中断 + 创建 Modbus 任务） */
void modbus_init(void);

/**
 * @brief 设置从站地址（多板系统由拨码决定，板号 = addr + 1）
 * @param addr 1~247；传 0 或超出范围则忽略
 */
void modbus_set_addr(uint8_t addr);

/**
 * @brief 更新反馈电压（4x24~4x27，单位 mV）
 * 由 app 层周期调用；顺序固定为 振门/抖门/副振/主振
 */
void modbus_adc_set(uint16_t gate_main, uint16_t gate_sub,
                    uint16_t vib_sub, uint16_t vib_main);

/**
 * @brief 扩展寄存器区（0x0020~0x0FFF）钩子，由 app/mode 层注册
 *
 * read/check/write 返回 0=成功；非 0 返回 Modbus 异常码（0x02/0x03/0x04/0x06）。
 * check 用于 FC16 整帧预校验，保证任一寄存器非法则整帧不落盘。
 * on_link_lost 在通信超时（无有效帧超过 comm_timeout_ms）时调用一次；
 * on_link_restored 在超时后重新收到有效帧时调用一次。
 */
typedef struct
{
    uint8_t (*read)(uint16_t addr, uint16_t *val);
    uint8_t (*check)(uint16_t addr, uint16_t val);
    uint8_t (*write)(uint16_t addr, uint16_t val);
    uint16_t (*comm_timeout_ms)(void);
    void (*on_link_lost)(void);
    void (*on_link_restored)(void);
} mb_ext_hooks_t;

void modbus_register_ext(const mb_ext_hooks_t *h);

/* 供 app/mode 层读取协议层统计与共享状态 */
uint16_t modbus_legacy_status(void); /* 旧状态字（0x0010）当前值 */
uint16_t modbus_alarm_get(void);     /* 报警码（0x0013） */
uint16_t modbus_cal_ref_get(void);   /* 标定砝码重量（0x000D） */
uint32_t modbus_count32_get(void);   /* 32 位累计包数 */
void modbus_count_clear(void);       /* 清累计包数（16/32 位同时清） */
uint32_t modbus_crc_error_count(void);
uint32_t modbus_frame_error_count(void);
uint8_t modbus_link_ok(void); /* 1=通信正常（超时前收到过有效帧） */

#endif /* __MODBUS_H */
