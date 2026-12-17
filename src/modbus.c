/**
 * @file  modbus.c
 * @brief Modbus RTU 从站实现（USART2，RS-232 经 SP3232 到 J3）
 *
 * 寄存器表（最小集，后续按 HMI 工程扩展）：
 *   线圈 0x (FC01/05/0F)：0=蜂鸣器(PA1) 1=振门(PA9/PA8) 2=抖门(PA11/PA10)
 *   离散输入 1x (FC02)  ：0~5=拨码位 6=光耦SN1 7=光耦SN2
 *   输入/保持寄存器 (FC03/04)：0=拨码原始值 1=光耦位图 2=固件版本
 *
 * 收帧方式：逐字节中断收 + 总线空闲（≥2 ms 无新字节）判为一帧结束。
 */
#include <string.h>
#include "cmsis_os.h"
#include "usart.h"
#include "board.h"
#include "buzzer.h"
#include "modbus.h"

#define MB_BUF_SIZE     64   /* 帧缓冲，满足常规 HMI 读写 */
#define MB_GAP_MS       2    /* 帧间静默阈值：115200 下 3.5 字符约 0.3 ms，取 2 ms 留余量 */

#define MB_COIL_NUM     3
#define MB_DI_NUM       8
#define MB_REG_NUM      3
#define MB_FW_VERSION   0x0100

static uint8_t  s_rx_buf[MB_BUF_SIZE];
static volatile uint16_t s_rx_len;
static volatile uint32_t s_last_rx_tick;
static uint8_t  s_rx_byte;

static uint8_t  s_coils[MB_COIL_NUM];
static uint16_t s_regs[MB_REG_NUM];

/* ── 门控：TC118S 反相驱动，INA 低 + INB 高 = 动作，双高 = 刹车/关闭 ── */
static void door_write(uint16_t ina_pin, uint16_t inb_pin, uint8_t on)
{
    HAL_GPIO_WritePin(BOARD_GATE_PORT, ina_pin, on ? GPIO_PIN_RESET : GPIO_PIN_SET);
    HAL_GPIO_WritePin(BOARD_GATE_PORT, inb_pin, GPIO_PIN_SET);
}

static void coil_apply(uint16_t addr, uint8_t on)
{
    switch (addr)
    {
    case 0: buzzer_set(on); break;
    case 1: door_write(BOARD_GATE_ZHEN_A, BOARD_GATE_ZHEN_B, on); break;
    case 2: door_write(BOARD_GATE_DOU_A, BOARD_GATE_DOU_B, on); break;
    default: break;
    }
}

static uint8_t di_read(uint16_t addr)
{
    uint8_t dip = board_dip_get();
    uint8_t opt = board_opto_get();

    if (addr < 6) return (dip >> addr) & 0x01;
    if (addr < 8) return (opt >> (addr - 6)) & 0x01;
    return 0;
}

static uint8_t coil_read(uint16_t addr)
{
    return (addr < MB_COIL_NUM) ? s_coils[addr] : 0;
}

static void regs_refresh(void)
{
    s_regs[0] = board_dip_get();
    s_regs[1] = board_opto_get();
    s_regs[2] = MB_FW_VERSION;
}

/* Modbus CRC16（多项式 0xA001，低位先行） */
static uint16_t crc16(const uint8_t *data, uint16_t len)
{
    uint16_t crc = 0xFFFF;
    for (uint16_t i = 0; i < len; i++)
    {
        crc ^= data[i];
        for (uint8_t b = 0; b < 8; b++)
        {
            crc = (crc & 0x01) ? (uint16_t)((crc >> 1) ^ 0xA001) : (uint16_t)(crc >> 1);
        }
    }
    return crc;
}

static void mb_reply(uint8_t *frame, uint16_t len)
{
    uint16_t crc = crc16(frame, len);
    frame[len++] = (uint8_t)(crc & 0xFF);
    frame[len++] = (uint8_t)(crc >> 8);
    /* 应答必须在帧间隔内发出，超时 100 ms 足够 8~20 字节 */
    HAL_UART_Transmit(&huart2, frame, len, 100);
}

/* 异常应答：功能码最高位置 1 + 异常码 */
static void mb_exception(const uint8_t *req, uint8_t code)
{
    uint8_t rsp[5] = {req[0], (uint8_t)(req[1] | 0x80), code, 0, 0};
    mb_reply(rsp, 3);
}

/* 位读取通用实现：把 count 个位打包进应答的 PDU 数据段 */
static void pack_bits(uint8_t *rsp, uint16_t count, uint8_t (*get)(uint16_t), uint16_t start)
{
    uint8_t bytes = (uint8_t)((count + 7) / 8);
    rsp[2] = bytes;
    memset(&rsp[3], 0, bytes);
    for (uint16_t i = 0; i < count; i++)
    {
        if (get((uint16_t)(start + i))) rsp[3 + i / 8] |= (uint8_t)(1 << (i % 8));
    }
}

static void mb_handle(const uint8_t *req, uint16_t len)
{
    if (len < 8) return;                              /* 最短帧：地址+功能+4字段+CRC */
    if (req[0] != MODBUS_SLAVE_ADDR) return;          /* 非本站 */
    if (crc16(req, (uint16_t)(len - 2)) !=
        (uint16_t)(req[len - 2] | (req[len - 1] << 8))) return; /* CRC 错，丢弃 */

    uint8_t  fc     = req[1];
    uint16_t start  = (uint16_t)((req[2] << 8) | req[3]);
    uint16_t arg    = (uint16_t)((req[4] << 8) | req[5]);
    uint8_t  rsp[MB_BUF_SIZE];
    uint16_t rsp_len = 0;

    switch (fc)
    {
    case 0x01: /* 读线圈：状态取自 s_coils 缓存 */
        if (arg == 0 || (start + arg) > MB_COIL_NUM)
        {
            mb_exception(req, 0x02);
            return;
        }
        rsp[0] = req[0];
        rsp[1] = fc;
        pack_bits(rsp, arg, coil_read, start);
        rsp_len = (uint16_t)(3 + rsp[2]);
        break;

    case 0x02: /* 读离散输入：拨码与光耦 */
        if (arg == 0 || (start + arg) > MB_DI_NUM)
        {
            mb_exception(req, 0x02);
            return;
        }
        rsp[0] = req[0];
        rsp[1] = fc;
        pack_bits(rsp, arg, di_read, start);
        rsp_len = (uint16_t)(3 + rsp[2]);
        break;

    case 0x03: /* 读保持寄存器 */
    case 0x04: /* 读输入寄存器 */
        if (arg == 0 || (start + arg) > MB_REG_NUM)
        {
            mb_exception(req, 0x02);
            return;
        }
        regs_refresh();
        rsp[0] = req[0]; rsp[1] = fc; rsp[2] = (uint8_t)(arg * 2);
        for (uint16_t i = 0; i < arg; i++)
        {
            rsp[3 + i * 2]     = (uint8_t)(s_regs[start + i] >> 8);
            rsp[4 + i * 2]     = (uint8_t)(s_regs[start + i] & 0xFF);
        }
        rsp_len = (uint16_t)(3 + arg * 2);
        break;

    case 0x05: /* 写单个线圈，0xFF00=ON，0x0000=OFF */
        if (start >= MB_COIL_NUM || (arg != 0xFF00 && arg != 0x0000))
        {
            mb_exception(req, 0x02);
            return;
        }
        s_coils[start] = (arg == 0xFF00) ? 1 : 0;
        coil_apply(start, s_coils[start]);
        memcpy(rsp, req, 6); /* 原样回显地址/功能/地址/值 */
        rsp_len = 6;
        break;

    default:
        mb_exception(req, 0x01); /* 不支持的功能码 */
        return;
    }

    mb_reply(rsp, rsp_len);
}

static void modbus_task(void *argument)
{
    (void)argument;
    uint8_t frame[MB_BUF_SIZE];

    for (;;)
    {
        osDelay(1);

        if (s_rx_len == 0) continue;
        if ((osKernelGetTickCount() - s_last_rx_tick) < MB_GAP_MS) continue;

        /* 取帧期间屏蔽接收中断，避免与 ISR 争用缓冲 */
        uint16_t len;
        taskENTER_CRITICAL();
        len = s_rx_len;
        memcpy(frame, s_rx_buf, len);
        s_rx_len = 0;
        taskEXIT_CRITICAL();

        mb_handle(frame, len);
    }
}

/* 逐字节接收中断：收满即重新挂接收，帧尾由任务按静默时间判定 */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance != USART2) return;

    if (s_rx_len < MB_BUF_SIZE) s_rx_buf[s_rx_len++] = s_rx_byte;
    else                        s_rx_len = 0; /* 溢出则丢帧重来 */

    s_last_rx_tick = osKernelGetTickCount();
    HAL_UART_Receive_IT(&huart2, &s_rx_byte, 1);
}

/**
 * @brief USART2 中断入口
 * @note  .ioc 里未勾选「USART2 global interrupt」，CubeMX 不会生成该函数，
 *        因此由本模块自带；将来若在 CubeMX 中启用 NVIC，请删除此函数与下面的
 *        NVIC 使能，避免重复定义。
 */
void USART2_IRQHandler(void)
{
    HAL_UART_IRQHandler(&huart2);
}

static const osThreadAttr_t s_modbus_task_attr = {
    .name       = "modbus",
    .stack_size = 512,
    .priority   = (osPriority_t)osPriorityAboveNormal,
};

void modbus_init(void)
{
    memset(s_coils, 0, sizeof(s_coils));
    regs_refresh();

    /* 中断优先级必须 >= configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY(5)，否则会破坏 RTOS 临界区 */
    HAL_NVIC_SetPriority(USART2_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(USART2_IRQn);

    HAL_UART_Receive_IT(&huart2, &s_rx_byte, 1);
    osThreadNew(modbus_task, NULL, &s_modbus_task_attr);
}
