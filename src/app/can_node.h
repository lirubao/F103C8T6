/**
 * @file  can_node.h
 * @brief 多头 CAN 多机应用层（1~16 节点，500 kbps）
 *
 * 报文约定（标准帧，11 位 ID）：
 *   0x100 + (节点号-1)  心跳/状态，周期默认 500 ms
 *     D0~D1 状态字，D2~D3 目标重量(0.1g)，D4~D5 当前重量(0.1g 有符号)，
 *     D6 编组号，D7 bit0=主机标志
 *   0x200 + (节点号-1)  单播命令；0x2FF 广播命令
 *     D0~D1 命令码，D2~D3 参数，D4 发送节点号，D5 bit0=主机标志
 *
 * 说明：本模块只负责收发、在线表与心跳超时检测；多节点协调逻辑在
 * mode_multihead.c 中完成。总线关闭恢复依赖 CAN 外设 AutoBusOff。
 */
#ifndef __CAN_NODE_H
#define __CAN_NODE_H

#include <stdint.h>

#define CAN_NODE_NUM        16U
#define CAN_HEARTBEAT_BASE  0x100U
#define CAN_CMD_BASE        0x200U
#define CAN_CMD_BROADCAST   0x2FFU

/* 应用层命令码 */
#define CAN_CMD_START       0x0001U /* 启动 */
#define CAN_CMD_STOP        0x0002U /* 停止 */
#define CAN_CMD_DISCH_HEAD  0x0003U /* 单头放料，arg=节点号 1~16 */
#define CAN_CMD_DISCH_ALL   0x0004U /* 全部放料 */
#define CAN_CMD_DISCH_GROUP 0x0005U /* 编组放料，arg=头位图 bit0..15 */
#define CAN_CMD_SET_GROUP   0x0006U /* 切换当前编组，arg=组号 0~7 */

typedef struct
{
    uint8_t  online;
    uint8_t  flags;    /* bit0=主机 */
    uint8_t  group;
    uint16_t status;
    uint16_t target;
    int16_t  weight;   /* 0.1g */
    uint32_t last_rx;  /* HAL tick */
} can_node_info_t;

typedef struct
{
    uint8_t  from;     /* 0=广播 */
    uint16_t cmd;
    uint16_t arg;
} can_cmd_t;

void    can_node_init(void);                 /* 配置滤波器并启动 CAN，读拨码节点号 */
void    can_node_enable(uint8_t enable);     /* 螺旋模式可关闭/抑制 CAN */
uint8_t can_node_enabled(void);
void    can_node_set_period(uint16_t ms);    /* 心跳周期，超时=3 倍（≥1500ms） */
void    can_node_poll(void);                 /* 10 ms 任务周期调用：收/发/超时 */
void    can_node_set_local(uint16_t status, uint16_t target, int16_t weight, uint8_t group);
const can_node_info_t *can_node_info(uint8_t node_id); /* 1~16 */
uint8_t can_node_local_id(void);             /* 1~16 */
uint8_t can_node_is_master(void);
uint8_t can_node_is_online(uint8_t node_id); /* 1~16，含本地节点 */
uint16_t can_node_online_map(void);          /* bit0=节点1 */
uint16_t can_node_offline_count(void);
uint8_t can_node_take_lost_event(void);      /* 1=本轮有节点掉线 */
void    can_node_send_cmd(uint8_t node, uint16_t cmd, uint16_t arg); /* node=0 广播 */
uint8_t can_node_take_cmd(can_cmd_t *out);   /* 1=取到一条待处理命令 */

#endif /* __CAN_NODE_H */
