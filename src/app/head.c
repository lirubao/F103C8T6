/**
 * @file  head.c
 * @brief 采样调度任务 + 旧 Modbus 动作兼容层
 *
 * 阶段 4 起，多头工艺状态机迁移到 mode_multihead.c；本文件保留 10 ms 周期任务
 * 负责称重采样、拨码/光耦消抖、ADC 反馈、喂狗，并把旧接口转发给当前工艺层。
 */
#include "cmsis_os.h"
#include "adc_fb.h"
#include "board.h"
#include "buzzer.h"
#include "dip.h"
#include "gate.h"
#include "head.h"
#include "modbus.h"
#include "opto.h"
#include "params.h"
#include "pwm.h"
#include "step.h"
#include "wdg.h"
#include "weigh.h"
#include "mode.h"
#include "mode_multihead.h"
#include "mode_screw.h"

#define HEAD_TICK_MS 10

void head_start(void) {
    if (mode_device_type() == 0U)
        mode_multihead_start();
    else
        (void)mode_screw_start();
}

void head_stop(void) {
    if (mode_device_type() == 0U)
        mode_multihead_stop();
    else
        mode_screw_stop();
}

void head_force_stop(void) {
    if (mode_device_type() == 0U)
        mode_multihead_force_stop();
    else
        mode_screw_force_stop();
}

void head_reset(void) {
    if (mode_device_type() == 0U)
        mode_multihead_reset();
    else
        mode_screw_reset();
}

void head_discharge(void) {
    if (mode_device_type() == 0U)
        mode_multihead_manual_discharge();
    else
        mode_screw_manual_unload();
}

uint16_t head_status(void) {
    if (mode_device_type() == 0U) return mode_multihead_status();
    return mode_screw_status();
}

static void head_task(void *argument) {
    (void)argument;

    for (;;) {
        /* 采样一次重量并同步给 Modbus（寄存器 4x17，按 16 位有符号解析）*/
        (void)weigh_read_raw();
        if (weigh_apply_done()) {
            /* 去皮/标定的多点平均已执行完成：把新校准值立即落盘 */
            weigh_cal_t cal;
            weigh_get_cal(&cal);
            params_cal_update(&cal);
        }
        modbus_weight_set((uint16_t)weigh_grams_stable()); /* HMI 显示用慢滤波值 */
        modbus_dbg_set(weigh_dbg_word(0), weigh_dbg_word(1));

        /* 拨码与光耦消抖：都按 10ms 节拍采样，连续多次一致才认账 */
        dip_poll();
        opto_poll();

        /* 反馈电压：门与振动的实际驱动状态，供断线/堵转判断 */
        adc_fb_poll();
        modbus_adc_set(adc_fb_mv(ADC_FB_GATE_MAIN), adc_fb_mv(ADC_FB_GATE_SUB),
                       adc_fb_mv(ADC_FB_VIB_SUB), adc_fb_mv(ADC_FB_VIB_MAIN));

        wdg_feed(); /* 看门狗未启用时为空操作 */

        if (mode_device_type() == 0U) {
            mode_multihead_tick();
            /* 仅空载待机时允许自动跟踪零点，加料/放料过程中关闭 */
            weigh_zero_track_set(mode_multihead_is_idle());
        } else {
            mode_screw_tick();
            /* 螺旋模式同样仅空载待机时允许零点跟踪 */
            weigh_zero_track_set(mode_screw_is_idle());
        }
        osDelay(HEAD_TICK_MS);
    }
}

/* 去皮：运行中或已有校准请求进行时拒绝，防止误触把运行中的秤清零 */
static void head_tare(void) {
    if ((head_status() & ST_RUN) || (weigh_flags() & WF_CAL_BUSY)) return;
    weigh_tare();
}

/* 标定：秤上放 ref_g01（0.1g）砝码后调用 */
static void head_calibrate(uint16_t ref_g01) {
    if (ref_g01 == 0U) return;
    if ((head_status() & ST_RUN) || (weigh_flags() & WF_CAL_BUSY)) return;
    weigh_calibrate(ref_g01);
}

static const osThreadAttr_t s_head_task_attr = {
    .name = "head",
    .stack_size = 1536, /* 含多头状态机/CAN/校准保存调用链，留足栈 */
    .priority = (osPriority_t)osPriorityNormal,
};

/* 供 Modbus 命令线圈/旧命令调用的动作钩子 */
static const mb_actions_t s_actions = {
    .on_start = head_start,
    .on_stop = head_stop,
    .on_reset = head_reset,
    .on_discharge = head_discharge,
    .on_tare = head_tare,
    .on_calibrate = head_calibrate,
};

void head_init(void) {
    step_init();
    gate_init();
    pwm_start();                  /* 初始化 TIM4 通道但保持输出关闭，等加料时使能 */
    weigh_init(params_cal_get()); /* 加载已保存的零点/比例 */
    /* 取零值延时与重量补偿跟随参数（称重初始化后显式同步一次） */
    weigh_zero_settle_set(g_params.settle_ms);
    weigh_set_compensation((int16_t)g_params.weight_comp);
    if (mode_device_type() == 0U)
        mode_multihead_sync_outputs();
    else
        screw_out_all_off(); /* 螺旋模式上电输出安全关闭 */

    modbus_register_actions(&s_actions);
    modbus_set_status(head_status);
    osThreadNew(head_task, NULL, &s_head_task_attr);
}
