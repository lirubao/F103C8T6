/**
 * @file  modbus.c
 * @brief Modbus RTU 从站实现（USART2，RS-232 经 SP3232 到 J3）
 *
 * ── 寄存器表（威纶通 HMI 交互用）──────────────────────────────────────────
 * 线圈 0x（FC01/05，HMI 用位按钮/开关）
 *   0 蜂鸣器(PA1)      电平型，1=响
 *   1 振门/称斗门      电平型，1=动作
 *   2 抖门/集料门      电平型，1=动作
 *   3 启动 / 4 停止 / 5 复位 / 6 计数清零
 *   7 参数保存 / 8 恢复默认 / 9 手动放料
 *                      命令型：写 1 执行后自动归零，读恒为 0
 *
 * 离散输入 1x（FC02，只读）
 *   0 光耦SN1(YX放料请求)  1 光耦SN2  2 运行中  3 就绪  4 报警
 *   5 参数未保存  6~7 预留
 *
 * 保持/输入寄存器 4x（FC03/04/06/16）
 *   0  目标重量(0.1g)   1 上偏重量   2 下偏重量   3 减速重量
 *   4  主振快加(‰)      5 主振中加   6 主振慢加   7 补料振动(‰)
 *   8  称斗开门(ms)     9 关门稳定(ms) 10 重量补偿(0.01g)
 *   11 步进速度(pps)    12 点动步数              ← 以上可写
 *   16 状态字   17 当前重量   18 累计包数   19 报警码   20 固件版本
 *   21/22 诊断：最近一帧原始字节（byte0/1、byte2/3）
 *                                               ← 以上只读
 *
 * 状态字位（寄存器 16）：见 modbus.h 的 ST_* 定义（bit0~bit7）
 * 报警码（寄存器 19）：0=无 1=称重超时 2=ADC故障 3=参数保存失败 4=步进堵转(预留)
 *
 * 收帧方式：逐字节中断收 + 总线空闲（≥2 ms 无新字节）判为一帧结束。
 */
#include <string.h>
#include "cmsis_os.h"
#include "usart.h"
#include "board.h"
#include "buzzer.h"
#include "crc16.h"
#include "modbus.h"
#include "pwm.h"

#define MB_BUF_SIZE     64   /* 帧缓冲，满足常规 HMI 读写 */
#define MB_GAP_MS       2    /* 帧间静默阈值：115200 下 3.5 字符约 0.3 ms，取 2 ms 留余量 */

#define MB_COIL_NUM     12
#define MB_COIL_CMD     3    /* 3 号及之后为命令型线圈（执行后自动归零）*/
#define MB_DI_NUM       8
#define MB_REG_NUM      28
#define MB_REG_WR_NUM   13   /* 4x 中可写的参数区 0~12（PARAM_REG_NUM）*/
#define MB_REG_CAL_REF  13   /* 标定砝码重量（0.1g），配合命令线圈 11 */
#define MB_REG_WR_LAST  MB_REG_CAL_REF /* 0~13 可写，14 起为只读/保留 */
#define MB_REG_STATUS   16   /* 状态字 */
#define MB_REG_WEIGHT   17   /* 当前重量 */
#define MB_REG_COUNT    18   /* 累计包数 */
#define MB_REG_ALARM    19   /* 报警码 */
#define MB_REG_VERSION  20   /* 固件版本 */
#define MB_REG_DBG0     21   /* 诊断：原始帧 byte0/1 */
#define MB_REG_DBG1     22   /* 诊断：原始帧 byte2/3 */
#define MB_REG_ADC0     24   /* 反馈电压 mV：振门 */
#define MB_REG_ADC1     25   /* 反馈电压 mV：抖门 */
#define MB_REG_ADC2     26   /* 反馈电压 mV：副振 */
#define MB_REG_ADC3     27   /* 反馈电压 mV：主振 */
#define MB_FW_VERSION   0x0101

/* 状态字位定义见 modbus.h（ST_*），
 * 本文件只负责把协议层状态与 app 层业务状态合并 */

/* 报警码 */
#define ALARM_NONE      0
#define ALARM_SAVE_FAIL 3

static const mb_params_hooks_t *s_params_hooks; /* app/params 层注入 */
static const mb_actions_t      *s_actions;      /* app/head 层注入 */
static uint16_t (*s_status_cb)(void);           /* app 层业务状态位 */

static uint8_t  s_rx_buf[MB_BUF_SIZE];
static volatile uint16_t s_rx_len;
static volatile uint32_t s_last_rx_tick;
static uint8_t  s_rx_byte;

static uint8_t  s_coils[MB_COIL_NUM]; /* 仅 0~2 有意义，命令型线圈读恒 0 */
static uint8_t  s_run;                /* 运行中 */
static uint16_t s_count;              /* 计数 */
static uint16_t s_alarm = ALARM_NONE; /* 报警码 */
static uint16_t s_weight;             /* 当前重量，由 app 层周期更新 */
static uint16_t s_cal_ref;            /* 标定砝码重量（0.1g）*/
static uint16_t s_dbg[2];             /* 诊断：最近一帧原始字节 */
static uint8_t  s_slave_addr = MODBUS_SLAVE_ADDR; /* 运行时可配（由拨码决定）*/
static uint16_t s_adc[4];              /* 反馈电压 mV：振门/抖门/副振/主振 */

/* ── 门控：TC118S 反相驱动，INA 低 + INB 高 = 动作，双高 = 刹车/关闭 ── */
static void door_write(uint16_t ina_pin, uint16_t inb_pin, uint8_t on)
{
    HAL_GPIO_WritePin(BOARD_GATE_PORT, ina_pin, on ? GPIO_PIN_RESET : GPIO_PIN_SET);
    HAL_GPIO_WritePin(BOARD_GATE_PORT, inb_pin, GPIO_PIN_SET);
}

static uint16_t status_word(void)
{
    uint16_t st = 0;

    if (s_run)                                  st |= ST_RUN;
    if (s_alarm == ALARM_NONE && !s_run)        st |= ST_READY;
    if (s_alarm != ALARM_NONE)                  st |= ST_ALARM;
    if (pwm_is_on())                            st |= ST_PWM;
    if (s_params_hooks && s_params_hooks->is_dirty && s_params_hooks->is_dirty())
                                                st |= ST_DIRTY;
    if (s_status_cb)                            st |= s_status_cb(); /* 业务状态位 */

    return st;
}

/* 命令型线圈：启动/停止/复位/清零/保存/恢复默认/手动放料 */
static void coil_command(uint16_t addr)
{
    switch (addr)
    {
    case 3: /* 启动：有报警时拒绝 */
        if (s_alarm == ALARM_NONE)
        {
            s_run = 1;
            if (s_actions && s_actions->on_start) s_actions->on_start();
        }
        break;
    case 4: /* 停止 */
        if (s_actions && s_actions->on_stop) s_actions->on_stop();
        s_run = 0;
        break;
    case 5: /* 复位 */
        if (s_actions && s_actions->on_reset) s_actions->on_reset();
        s_run = 0;
        s_alarm = ALARM_NONE;
        break;
    case 6: s_count = 0; break;
    case 7: /* 参数保存（app 层通过钩子注入）*/
        if (s_params_hooks && s_params_hooks->do_save &&
            s_params_hooks->do_save() != 0) s_alarm = ALARM_SAVE_FAIL;
        break;
    case 8: /* 恢复默认（app 层实现）*/
        if (s_params_hooks && s_params_hooks->do_restore_default)
            s_params_hooks->do_restore_default();
        break;
    case 9: /* 手动放料一次（待机状态清空秤斗）*/
        s_run = 0;
        if (s_actions && s_actions->on_discharge) s_actions->on_discharge();
        break;
    case 10: /* 去皮：当前读数作零点 */
        if (s_actions && s_actions->on_tare) s_actions->on_tare();
        break;
    case 11: /* 标定：按 4x13 的砝码重量换算比例 */
        if (s_actions && s_actions->on_calibrate) s_actions->on_calibrate(s_cal_ref);
        break;
    default: break;
    }
}

static void coil_write(uint16_t addr, uint8_t on)
{
    if (addr >= MB_COIL_CMD)
    {
        if (on) coil_command(addr); /* 命令型只在写 1 时动作 */
        return;
    }

    s_coils[addr] = on;
    switch (addr)
    {
    case 0: buzzer_set(on); break;
    case 1: door_write(BOARD_GATE_ZHEN_A, BOARD_GATE_ZHEN_B, on); break;
    case 2: door_write(BOARD_GATE_DOU_A, BOARD_GATE_DOU_B, on); break;
    default: break;
    }
}

static uint8_t coil_read(uint16_t addr)
{
    return (addr < MB_COIL_CMD) ? s_coils[addr] : 0;
}

static uint8_t di_read(uint16_t addr)
{
    uint16_t st = status_word();

    switch (addr)
    {
    case 0: return (board_opto_get() & 0x01) ? 1 : 0; /* SN1 */
    case 1: return (board_opto_get() & 0x02) ? 1 : 0; /* SN2 */
    case 2: return (st & ST_RUN) ? 1 : 0;
    case 3: return (st & ST_READY) ? 1 : 0;
    case 4: return (st & ST_ALARM) ? 1 : 0;
    case 5: return (st & ST_DIRTY) ? 1 : 0;
    default: return 0;
    }
}

/* 参数寄存器 0~6 通过 app 层注入的钩子读写 */
static uint16_t reg_read(uint16_t addr)
{
    if (addr < MB_REG_WR_NUM)
    {
        if (s_params_hooks && s_params_hooks->param_read)
            return s_params_hooks->param_read(addr);
        return 0;
    }

    switch (addr)
    {
    case MB_REG_CAL_REF: return s_cal_ref;
    case MB_REG_STATUS:  return status_word();
    case MB_REG_WEIGHT:  return s_weight;
    case MB_REG_COUNT:   return s_count;
    case MB_REG_ALARM:   return s_alarm;
    case MB_REG_VERSION: return MB_FW_VERSION;
    case MB_REG_DBG0:    return s_dbg[0];
    case MB_REG_DBG1:    return s_dbg[1];
    case MB_REG_ADC0:    return s_adc[0];
    case MB_REG_ADC1:    return s_adc[1];
    case MB_REG_ADC2:    return s_adc[2];
    case MB_REG_ADC3:    return s_adc[3];
    default: return 0; /* 预留区 */
    }
}

/* 返回 0 = 写入成功；1 = 地址只读或钩子未注册 */
static uint8_t reg_write(uint16_t addr, uint16_t value)
{
    if (addr == MB_REG_CAL_REF) /* 标定砝码重量：协议层自持，不需要 app */
    {
        s_cal_ref = value;
        return 0;
    }
    if (addr >= MB_REG_WR_NUM) return 1;
    if (!s_params_hooks || !s_params_hooks->param_write) return 1;
    return s_params_hooks->param_write(addr, value);
}

static void mb_reply(uint8_t *frame, uint16_t len)
{
    uint16_t crc = crc16_modbus(frame, len);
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

/* 读位类（FC01/FC02）*/
static void mb_read_bits(const uint8_t *req, uint8_t *rsp, uint16_t *rsp_len,
                         uint16_t start, uint16_t count, uint16_t max,
                         uint8_t (*get)(uint16_t))
{
    if (count == 0 || (start + count) > max)
    {
        mb_exception(req, 0x02);
        return;
    }
    rsp[0] = req[0];
    rsp[1] = req[1];
    pack_bits(rsp, count, get, start);
    *rsp_len = (uint16_t)(3 + rsp[2]);
}

/* 写多个寄存器（FC16）：先整帧校验，全部合法才落盘，避免半写 */
static void mb_write_regs(const uint8_t *req, uint16_t len, uint8_t *rsp, uint16_t *rsp_len)
{
    uint16_t start = (uint16_t)((req[2] << 8) | req[3]);
    uint16_t count = (uint16_t)((req[4] << 8) | req[5]);
    uint8_t  bytes = req[6];

    if (count == 0 || count > 8 || bytes != count * 2 ||
        len < (uint16_t)(9 + bytes))
    {
        mb_exception(req, 0x03); /* 非法数据值 */
        return;
    }
    /* 0~13 可写；14 起为只读或保留，越界报异常 02 */
    if (start > MB_REG_WR_LAST || (uint32_t)start + count > (uint32_t)MB_REG_WR_LAST + 1)
    {
        mb_exception(req, 0x02); /* 含只读或越界地址 */
        return;
    }

    for (uint16_t i = 0; i < count; i++)
    {
        reg_write((uint16_t)(start + i), (uint16_t)((req[7 + i * 2] << 8) | req[8 + i * 2]));
    }

    memcpy(rsp, req, 6); /* 回显：地址 + 功能码 + 起始 + 数量 */
    *rsp_len = 6;
}

void modbus_set_addr(uint8_t addr)
{
    if (addr >= 1 && addr <= 247) s_slave_addr = addr;
}

void modbus_adc_set(uint16_t gate_main, uint16_t gate_sub,
                    uint16_t vib_sub, uint16_t vib_main)
{
    s_adc[0] = gate_main;
    s_adc[1] = gate_sub;
    s_adc[2] = vib_sub;
    s_adc[3] = vib_main;
}

static void mb_handle(const uint8_t *req, uint16_t len)
{
    if (len < 8) return;                              /* 最短帧：地址+功能+4字段+CRC */
    if (req[0] != s_slave_addr) return;               /* 非本站 */
    if (crc16_modbus(req, (uint16_t)(len - 2)) !=
        (uint16_t)(req[len - 2] | (req[len - 1] << 8))) return; /* CRC 错，丢弃 */

    uint8_t  fc     = req[1];
    uint16_t start  = (uint16_t)((req[2] << 8) | req[3]);
    uint16_t arg    = (uint16_t)((req[4] << 8) | req[5]);
    uint8_t  rsp[MB_BUF_SIZE];
    uint16_t rsp_len = 0;

    switch (fc)
    {
    case 0x01: /* 读线圈 */
        mb_read_bits(req, rsp, &rsp_len, start, arg, MB_COIL_NUM, coil_read);
        break;

    case 0x02: /* 读离散输入 */
        mb_read_bits(req, rsp, &rsp_len, start, arg, MB_DI_NUM, di_read);
        break;

    case 0x03: /* 读保持寄存器 */
    case 0x04: /* 读输入寄存器 */
        if (arg == 0 || (start + arg) > MB_REG_NUM)
        {
            mb_exception(req, 0x02);
            return;
        }
        rsp[0] = req[0];
        rsp[1] = fc;
        rsp[2] = (uint8_t)(arg * 2);
        for (uint16_t i = 0; i < arg; i++)
        {
            uint16_t v = reg_read((uint16_t)(start + i));
            rsp[3 + i * 2] = (uint8_t)(v >> 8);
            rsp[4 + i * 2] = (uint8_t)(v & 0xFF);
        }
        rsp_len = (uint16_t)(3 + arg * 2);
        break;

    case 0x05: /* 写单个线圈，0xFF00=ON，0x0000=OFF */
        if (start >= MB_COIL_NUM || (arg != 0xFF00 && arg != 0x0000))
        {
            mb_exception(req, 0x02);
            return;
        }
        coil_write(start, (arg == 0xFF00) ? 1 : 0);
        memcpy(rsp, req, 6); /* 原样回显 */
        rsp_len = 6;
        break;

    case 0x06: /* 写单个保持寄存器 */
        if (start > MB_REG_WR_LAST)
        {
            mb_exception(req, 0x02);
            return;
        }
        reg_write(start, arg);
        memcpy(rsp, req, 6);
        rsp_len = 6;
        break;

    case 0x0F: /* 写多个线圈 */
    {
        uint16_t count = arg;
        uint8_t  bytes = req[6];

        if (count == 0 || count > 8 ||
            bytes != (uint8_t)((count + 7U) / 8U) || len < (uint16_t)(9U + bytes))
        {
            mb_exception(req, 0x03); /* 非法数据值 */
            return;
        }
        if (start >= MB_COIL_NUM || (uint32_t)start + count > MB_COIL_NUM)
        {
            mb_exception(req, 0x02); /* 越界 */
            return;
        }
        for (uint16_t i = 0; i < count; i++)
        {
            /* 位按 LSB 优先打包：第 i 位在 req[7 + i/8] 的 (i%8) 位 */
            uint8_t bit = (uint8_t)((req[7 + i / 8] >> (i % 8)) & 1U);
            coil_write((uint16_t)(start + i), bit);
        }
        memcpy(rsp, req, 6);
        rsp_len = 6;
        break;
    }

    case 0x10: /* 写多个保持寄存器 */
        mb_write_regs(req, len, rsp, &rsp_len);
        break;

    default:
        mb_exception(req, 0x01); /* 不支持的功能码 */
        return;
    }

    if (rsp_len) mb_reply(rsp, rsp_len);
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

void modbus_register_params(const mb_params_hooks_t *h)
{
    s_params_hooks = h;
}

void modbus_register_actions(const mb_actions_t *a)
{
    s_actions = a;
}

void modbus_set_status(uint16_t (*fn)(void))
{
    s_status_cb = fn;
}

void modbus_count_inc(void)
{
    if (s_count < 0xFFFF) s_count++;
}

void modbus_weight_set(uint16_t weight)
{
    s_weight = weight;
}

void modbus_dbg_set(uint16_t word0, uint16_t word1)
{
    s_dbg[0] = word0;
    s_dbg[1] = word1;
}

void modbus_init(void)
{
    memset(s_coils, 0, sizeof(s_coils));

    /* 中断优先级必须 >= configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY(5)，否则会破坏 RTOS 临界区 */
    HAL_NVIC_SetPriority(USART2_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(USART2_IRQn);

    HAL_UART_Receive_IT(&huart2, &s_rx_byte, 1);
    osThreadNew(modbus_task, NULL, &s_modbus_task_attr);
}
