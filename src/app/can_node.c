/**
 * @file  can_node.c
 * @brief 多头 CAN 多机应用层：心跳、在线表、命令队列、掉线检测
 */
#include <string.h>
#include "stm32f1xx_hal.h"
#include "can.h"
#include "dip.h"
#include "can_node.h"

#define CAN_CMD_Q_LEN   8U
#define CAN_DEFAULT_HB  500U
#define CAN_MIN_TIMEOUT 1500U

static can_node_info_t s_nodes[CAN_NODE_NUM]; /* 节点 1~16 */
static can_node_info_t s_local;
static uint8_t  s_local_idx;      /* 0~15 */
static uint8_t  s_master;
static uint8_t  s_enabled;
static uint8_t  s_started;
static uint16_t s_period_ms = CAN_DEFAULT_HB;
static uint16_t s_timeout_ms = CAN_MIN_TIMEOUT;
static uint32_t s_last_tx;
static uint16_t s_offline_cnt;
static uint8_t  s_lost_event;

static can_cmd_t s_cmd_q[CAN_CMD_Q_LEN];
static uint8_t  s_q_head;
static uint8_t  s_q_tail;
static uint8_t  s_q_count;

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static void wr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)(v >> 8);
}

static uint8_t local_online(void)
{
    return (s_enabled && s_started) ? 1U : 0U;
}

static uint8_t can_tx(uint32_t std_id, const uint8_t data[8])
{
    if (!local_online()) return 0;

    CAN_TxHeaderTypeDef hdr = {0};
    uint32_t mailbox = 0;
    hdr.StdId = std_id;
    hdr.ExtId = 0;
    hdr.IDE   = CAN_ID_STD;
    hdr.RTR   = CAN_RTR_DATA;
    hdr.DLC   = 8;
    return (HAL_CAN_AddTxMessage(&hcan, &hdr, data, &mailbox) == HAL_OK) ? 1U : 0U;
}

static void cmd_push(uint8_t from, uint16_t cmd, uint16_t arg)
{
    if (s_q_count >= CAN_CMD_Q_LEN) return; /* 队列满丢弃最旧以外的策略：直接丢新 */
    s_cmd_q[s_q_head].from = from;
    s_cmd_q[s_q_head].cmd  = cmd;
    s_cmd_q[s_q_head].arg  = arg;
    s_q_head = (uint8_t)((s_q_head + 1U) % CAN_CMD_Q_LEN);
    s_q_count++;
}

/* 解析一帧接收报文 */
static void can_rx_one(const CAN_RxHeaderTypeDef *hdr, const uint8_t d[8])
{
    if (hdr->IDE != CAN_ID_STD || hdr->RTR != CAN_RTR_DATA) return;

    uint32_t id = hdr->StdId;
    uint32_t now = HAL_GetTick();

    if (id >= CAN_HEARTBEAT_BASE && id < (CAN_HEARTBEAT_BASE + CAN_NODE_NUM))
    {
        uint8_t idx = (uint8_t)(id - CAN_HEARTBEAT_BASE);
        if (idx == s_local_idx) return; /* 忽略自身回环 */
        can_node_info_t *n = &s_nodes[idx];
        n->status  = rd16(&d[0]);
        n->target  = rd16(&d[2]);
        n->weight  = (int16_t)rd16(&d[4]);
        n->group   = d[6];
        n->flags   = d[7];
        n->online  = 1U;
        n->last_rx = now;
        return;
    }

    if (id == CAN_CMD_BROADCAST || (id >= CAN_CMD_BASE && id < (CAN_CMD_BASE + CAN_NODE_NUM)))
    {
        uint8_t target_idx = (id == CAN_CMD_BROADCAST) ? 0xFFU : (uint8_t)(id - CAN_CMD_BASE);
        if (target_idx != 0xFFU && target_idx != s_local_idx) return;

        uint8_t from = d[4]; /* 发送节点号，0 表示总线测试工具 */
        cmd_push(from, rd16(&d[0]), rd16(&d[2]));
    }
}

void can_node_init(void)
{
    memset(s_nodes, 0, sizeof(s_nodes));
    memset(&s_local, 0, sizeof(s_local));
    s_local_idx = dip_addr();
    s_master    = dip_is_master();
    s_enabled   = 1U;
    s_started   = 0U;
    s_period_ms = CAN_DEFAULT_HB;
    s_timeout_ms = CAN_MIN_TIMEOUT;
    s_last_tx   = 0U;
    s_offline_cnt = 0U;
    s_lost_event = 0U;
    s_q_head = s_q_tail = s_q_count = 0U;
    s_local.flags = s_master ? 0x01U : 0x00U;

    CAN_FilterTypeDef flt = {0};
    flt.FilterBank           = 0;
    flt.FilterMode           = CAN_FILTERMODE_IDMASK;
    flt.FilterScale          = CAN_FILTERSCALE_32BIT;
    flt.FilterIdHigh         = 0x0000;
    flt.FilterIdLow          = 0x0000;
    flt.FilterMaskIdHigh     = 0x0000;
    flt.FilterMaskIdLow      = 0x0000;
    flt.FilterFIFOAssignment = CAN_RX_FIFO0;
    flt.FilterActivation     = ENABLE;
    flt.SlaveStartFilterBank = 14U;

    if (HAL_CAN_ConfigFilter(&hcan, &flt) == HAL_OK)
    {
        if (HAL_CAN_Start(&hcan) == HAL_OK) s_started = 1U;
    }
}

void can_node_enable(uint8_t enable)
{
    if (enable)
    {
        if (!s_started)
        {
            if (HAL_CAN_Start(&hcan) == HAL_OK) s_started = 1U;
        }
        s_enabled = 1U;
    }
    else
    {
        s_enabled = 0U;
        if (s_started)
        {
            (void)HAL_CAN_Stop(&hcan);
            s_started = 0U;
        }
    }
}

uint8_t can_node_enabled(void) { return s_enabled; }

void can_node_set_period(uint16_t ms)
{
    if (ms < 50U) ms = 50U;
    if (ms > 5000U) ms = 5000U;
    s_period_ms = ms;
    s_timeout_ms = (uint16_t)(ms * 3U);
    if (s_timeout_ms < CAN_MIN_TIMEOUT) s_timeout_ms = CAN_MIN_TIMEOUT;
}

void can_node_set_local(uint16_t status, uint16_t target, int16_t weight, uint8_t group)
{
    s_local.status = status;
    s_local.target = target;
    s_local.weight = weight;
    s_local.group  = group;
    s_local.flags  = s_master ? 0x01U : 0x00U;
}

void can_node_poll(void)
{
    uint32_t now = HAL_GetTick();

    if (!s_enabled) return;

    /* AutoBusOff 后若外设不在监听态，尝试重新启动一次 */
    if (s_started && HAL_CAN_GetState(&hcan) != HAL_CAN_STATE_LISTENING)
    {
        if (HAL_CAN_Start(&hcan) != HAL_OK) s_started = 0U;
    }

    /* 接收：一次最多处理 8 帧，避免长时间占用 10ms 任务 */
    CAN_RxHeaderTypeDef rx = {0};
    uint8_t data[8];
    for (uint8_t i = 0; i < 8U; i++)
    {
        if (!s_started || HAL_CAN_GetRxFifoFillLevel(&hcan, CAN_RX_FIFO0) == 0U) break;
        if (HAL_CAN_GetRxMessage(&hcan, CAN_RX_FIFO0, &rx, data) == HAL_OK)
            can_rx_one(&rx, data);
    }

    /* 在线表超时：只统计远端节点，本地节点始终在线 */
    for (uint8_t i = 0; i < CAN_NODE_NUM; i++)
    {
        if (i == s_local_idx) continue;
        can_node_info_t *n = &s_nodes[i];
        if (n->online && (now - n->last_rx) > s_timeout_ms)
        {
            n->online = 0U;
            s_offline_cnt++;
            s_lost_event = 1U;
        }
    }

    /* 本地心跳发送 */
    if (local_online() && (now - s_last_tx) >= s_period_ms)
    {
        uint8_t d[8] = {0};
        wr16(&d[0], s_local.status);
        wr16(&d[2], s_local.target);
        wr16(&d[4], (uint16_t)s_local.weight);
        d[6] = s_local.group;
        d[7] = s_local.flags;
        if (can_tx(CAN_HEARTBEAT_BASE + s_local_idx, d)) s_last_tx = now;
    }
}

const can_node_info_t *can_node_info(uint8_t node_id)
{
    if (node_id < 1U || node_id > CAN_NODE_NUM) return NULL;
    if ((uint8_t)(node_id - 1U) == s_local_idx)
    {
        s_local.online = local_online();
        return &s_local;
    }
    return &s_nodes[node_id - 1U];
}

uint8_t can_node_local_id(void) { return (uint8_t)(s_local_idx + 1U); }
uint8_t can_node_is_master(void) { return s_master; }

uint8_t can_node_is_online(uint8_t node_id)
{
    if (node_id < 1U || node_id > CAN_NODE_NUM) return 0U;
    if ((uint8_t)(node_id - 1U) == s_local_idx) return local_online();
    return s_nodes[node_id - 1U].online;
}

uint16_t can_node_online_map(void)
{
    uint16_t map = 0;
    for (uint8_t i = 0; i < CAN_NODE_NUM; i++)
    {
        uint8_t on = (i == s_local_idx) ? local_online() : s_nodes[i].online;
        if (on) map |= (uint16_t)(1U << i);
    }
    return map;
}

uint16_t can_node_offline_count(void) { return s_offline_cnt; }

uint8_t can_node_take_lost_event(void)
{
    uint8_t e = s_lost_event;
    s_lost_event = 0U;
    return e;
}

void can_node_send_cmd(uint8_t node, uint16_t cmd, uint16_t arg)
{
    uint32_t id;
    if (node == 0U) id = CAN_CMD_BROADCAST;
    else if (node <= CAN_NODE_NUM) id = CAN_CMD_BASE + (uint32_t)(node - 1U);
    else return;

    uint8_t d[8] = {0};
    wr16(&d[0], cmd);
    wr16(&d[2], arg);
    d[4] = (uint8_t)(s_local_idx + 1U);
    d[5] = s_master ? 0x01U : 0x00U;
    (void)can_tx(id, d);
}

uint8_t can_node_take_cmd(can_cmd_t *out)
{
    if (!out || s_q_count == 0U) return 0U;
    *out = s_cmd_q[s_q_tail];
    s_q_tail = (uint8_t)((s_q_tail + 1U) % CAN_CMD_Q_LEN);
    s_q_count--;
    return 1U;
}
