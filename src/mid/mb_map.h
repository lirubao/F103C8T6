/**
 * @file  mb_map.h
 * @brief 双工艺 Modbus 扩展寄存器地址规划（零基寻址，4x 保持寄存器）
 *
 * 32 位数据占两个连续寄存器，高字在前；单位：重量 0.1 g（高精度 0.01 g）、
 * 时间 ms、频率 Hz、占空比 ‰。命令寄存器统一写 1 触发，执行结果见 0x0070~0x0073。
 */
#ifndef __MB_MAP_H
#define __MB_MAP_H

/* ── 公共扩展区 0x0020~0x003F ───────────────────────────────── */
#define MB_REG_DEVICE_TYPE     0x0020U /* 0=多头分装机 1=螺旋包装机 */
#define MB_REG_STATUS_FULL     0x0021U /* 完整状态字（低 8 位同 0x0010，高位扩展） */
#define MB_REG_MODE_STATE      0x0022U /* 公共工艺状态码 */
#define MB_REG_FAULT_CODE      0x0023U /* 主故障码 */
#define MB_REG_FAULT_LOW       0x0024U /* 故障位图低 16 位 */
#define MB_REG_FAULT_HIGH      0x0025U /* 故障位图高 16 位 */
#define MB_REG_WEIGH_FLAGS     0x0026U /* 称重标志字 WF_* */
#define MB_REG_WEIGHT32_HI     0x0027U /* 当前重量 0.01g int32 高字 */
#define MB_REG_WEIGHT32_LO     0x0028U /* 当前重量 0.01g int32 低字 */
#define MB_REG_COUNT32_HI      0x0029U /* 累计包数 uint32 高字 */
#define MB_REG_COUNT32_LO      0x002AU /* 累计包数 uint32 低字 */
#define MB_REG_RECIPE_CUR      0x002BU /* 当前配方号 */
#define MB_REG_CAL_STATE       0x002CU /* 校准状态码 */
#define MB_REG_SERIAL_CFG      0x002DU /* 串口配置编码 0..2 */
#define MB_REG_FW_VERSION      0x002EU /* 主/次版本 */
#define MB_REG_FW_BUILD        0x002FU /* 构建号 */
#define MB_REG_CRC_ERR_CNT     0x0030U /* CRC 错误计数 */
#define MB_REG_FRAME_ERR_CNT   0x0031U /* 异常帧计数 */
#define MB_REG_COMM_POLICY     0x0032U /* 0=保持 1=安全停机 */
#define MB_REG_COMM_TIMEOUT    0x0033U /* ms */
#define MB_REG_RESET_REASON    0x0034U /* 复位原因/看门狗计数 */
#define MB_REG_LOG_EVENT       0x0035U /* 最近日志事件 */
#define MB_REG_STORAGE_VER     0x0036U /* 存储结构版本 */
#define MB_REG_PARAM_CRC       0x0037U /* 参数块 CRC（预留） */
#define MB_REG_ADDR_CFG        0x0038U /* Modbus 站号配置 0=跟随拨码 */
#define MB_REG_COMMON_END      0x003FU

/* ── 命令区 0x0040~0x005F（写 1 触发） ──────────────────────── */
#define MB_CMD_START           0x0040U /* 启动 */
#define MB_CMD_STOP            0x0041U /* 停止 */
#define MB_CMD_ESTOP           0x0042U /* 急停 */
#define MB_CMD_RESET           0x0043U /* 复位/清报警 */
#define MB_CMD_ZERO            0x0044U /* 清零（去皮置零） */
#define MB_CMD_CLR_COUNT       0x0045U /* 清累计包数 */
#define MB_CMD_CLEAR_MAT       0x0046U /* 清料 */
#define MB_CMD_DISCHARGE       0x0047U /* 手动放料一次 */
#define MB_CMD_SAVE            0x0048U /* 参数保存 */
#define MB_CMD_DEFAULT         0x0049U /* 恢复默认 */
#define MB_CMD_TARE            0x004AU /* 零点校准 */
#define MB_CMD_CAL             0x004BU /* 砝码校准（用 0x000D 砝码重量） */
#define MB_CMD_SWITCH_MODE     0x004CU /* 切换 device_type（目标 0x0076） */
#define MB_CMD_APPLY_RECIPE    0x004DU /* 应用/切换配方（目标 0x0077） */
#define MB_CMD_SAVE_RECIPE     0x004EU /* 保存当前参数到配方 */
#define MB_CMD_LOAD_RECIPE     0x004FU /* 读取配方到当前参数 */
#define MB_CMD_SINGLE_DISCH    0x0050U /* 多头：单头放料 */
#define MB_CMD_ALL_DISCH       0x0051U /* 多头：全部放料 */
#define MB_CMD_GROUP_DISCH     0x0052U /* 多头：编组放料 */
#define MB_CMD_LOOP_TOGGLE     0x0053U /* 多头：循环放料启/停 */
#define MB_CMD_GLOOP_TOGGLE    0x0054U /* 多头：整组循环启/停 */
#define MB_CMD_SEQ_TOGGLE      0x0055U /* 多头：同时按序启/停 */
#define MB_CMD_LINKTEST_TOGGLE 0x0056U /* 多头：连机测试启/停 */
#define MB_CMD_EMPTYRUN_TOGGLE 0x0057U /* 多头：空包运行启/停 */
#define MB_CMD_FEED            0x0058U /* 螺旋：供料 */
#define MB_CMD_STIR_TOGGLE     0x0059U /* 螺旋：搅拌启/停 */
#define MB_CMD_SET_CONFIRM     0x005AU /* 螺旋：设定确认 */
#define MB_CMD_MAN_CLAMP       0x005BU /* 螺旋：手动夹袋 */
#define MB_CMD_MAN_RELEASE     0x005CU /* 螺旋：手动松袋 */
#define MB_CMD_MAN_UNLOAD      0x005DU /* 螺旋：手动卸料 */
#define MB_CMD_AUTOFEED_TOGGLE 0x005EU /* 螺旋：自动供料启/停 */
#define MB_CMD_BASE            0x0040U
#define MB_CMD_END             0x005FU

/* ── 命令握手/参数区 0x0070~0x007F ─────────────────────────── */
#define MB_REG_LAST_CMD        0x0070U
#define MB_REG_LAST_RESULT     0x0071U
#define MB_REG_CMD_SEQ         0x0072U
#define MB_REG_CMD_BUSY        0x0073U
#define MB_REG_BOOT_COUNT      0x0074U
#define MB_REG_PROTO_VER       0x0075U
#define MB_REG_TARGET_TYPE     0x0076U
#define MB_REG_TARGET_RECIPE   0x0077U
#define MB_REG_TARGET_HEAD     0x0078U
#define MB_REG_TARGET_GROUP    0x0079U

/* 命令结果码（0x0071） */
#define MB_RES_OK              0U
#define MB_RES_RUNNING         1U /* 运行中禁止 */
#define MB_RES_MODE_MISMATCH   2U /* 模式不匹配 */
#define MB_RES_RANGE           3U /* 参数越界 */
#define MB_RES_NOT_READY       4U /* 未标定/未就绪 */
#define MB_RES_BUSY            5U /* 忙 */
#define MB_RES_FLASH_FAIL      6U /* Flash 保存失败 */
#define MB_RES_COND            7U /* 条件不满足（非停机态等） */
#define MB_RES_OTHER           8U /* 其他/未实现 */

/* ── 多头专属区 0x0080~0x00BF ───────────────────────────────── */
#define MB_REG_MH_BASE         0x0080U
#define MB_REG_MH_COUNT        0x0040U
#define MH_SUBMODE             0x00U /* 0 称重 1 数粒 2 补重 */
#define MH_GRAIN_WEIGHT        0x01U /* 数粒单粒重量 0.1g */
#define MH_GRAIN_INTERVAL      0x02U /* 数粒间隔 ms */
#define MH_COUNT_TIME          0x03U /* 计数时间 ms */
#define MH_VIB_CENTER_FREQ     0x04U /* 主振中心频率 Hz */
#define MH_CLEAN_SPEED         0x05U /* 清料速度 ‰ */
#define MH_DECEL_FREQ_ADJ      0x06U /* 减速频率调整 Hz */
#define MH_MIN_VIB_SPEED       0x07U /* 最慢震动速度 Hz */
#define MH_SUB_CENTER_FREQ     0x08U /* 补料中心频率 Hz */
#define MH_SUB_PERIODIC        0x09U /* 补料周期振动开关 */
#define MH_SUB_STOP_DELAY      0x0AU /* 补料停振延时 ms */
#define MH_SUB_VIB_TIME        0x0BU /* 补料振动时间 ms */
#define MH_DISCH_MODE          0x0CU /* 放料方式 0~6 */
#define MH_GROUP_CUR           0x0DU /* 当前编组号 0~7，写入时从组表装载掩码 */
#define MH_GROUP_MASK          0x0EU /* 当前编组使能掩码，16位 bit0=头1..bit15=头16 */
#define MH_GROUP_BAGS          0x0FU /* 组内目标包数 */
#define MH_JAM_WEIGHT          0x10U /* 堵料阈值 0.1g */
#define MH_JAM_TIME            0x11U /* 堵料判定时间 ms */
#define MH_EMPTY_TIME          0x12U /* 无料判定时间 ms */
#define MH_EMPTY_DELTA         0x13U /* 无料变化阈值 0.1g */
#define MH_SEND_DONE_DELAY     0x14U /* 送放料完成延时 ms */
#define MH_SEND_DONE_TIME      0x15U /* 送放料完成时长 ms */
#define MH_INTERVAL_DELAY      0x16U /* 间隔放料延时 ms */
#define MH_BUCKET_CLOSE_DELAY  0x17U /* 称斗关门延时 ms */
#define MH_CHANNEL_TIME        0x18U /* 下料通道时间 ms */
#define MH_COLLECT_TIME        0x19U /* 集料斗集料时间 ms */
#define MH_PRE_OPEN_TIME       0x1AU /* 预放料开门时间 ms */
#define MH_PRE_CLOSE_TIME      0x1BU /* 预放料关门时间 ms */
#define MH_DOOR_FORCE          0x1CU /* 开门电机力度 ‰ */
#define MH_POWERON_DOOR        0x1DU /* 上电称斗门状态 */
#define MH_STOP_ALLOW_DISCH    0x1EU /* 停止允许下料 */
#define MH_AUTO_DISCH          0x1FU /* 自动放料 */
#define MH_REQ_MODE            0x20U /* 下料请求模式 */
#define MH_PEDAL_EN            0x21U /* 脚踏功能 */
#define MH_SEND_SIGNAL_MODE    0x22U /* 发送到料信号模式 */
#define MH_LINK_TEST           0x23U /* 连机测试 */
#define MH_EMPTY_RUN           0x24U /* 空包运行 */
#define MH_PACK_SIGNAL         0x25U /* 包装机信号状态（只读） */
#define MH_DISCH_SUBSTATE      0x26U /* 放料子状态（只读） */
#define MH_CAN_ONLINE_MAP      0x27U /* CAN 在线位图（只读） */
#define MH_NODE_ID             0x28U /* 本节点号（只读） */
#define MH_NODE_ROLE           0x29U /* 本节点角色（只读） */
#define MH_HEARTBEAT_MS        0x2AU /* 心跳周期 ms */
#define MH_OFFLINE_CNT         0x2BU /* 掉线计数（只读） */
#define MH_OFFLINE_POLICY      0x2CU /* 离线策略 0=保持 1=停机 */
#define MH_ONLINE_NUM          0x2DU /* 在线节点数（只读） */
#define MH_RESULT_WEIGHT       0x2EU /* 本次放料结果重量（只读） */
#define MH_LAST_DEV            0x2FU /* 上次放料偏差（只读） */

/* 8 组称头成员掩码表（偏移 0x30~0x37，对应寄存器 0x00B0~0x00B7）
 * 每组 16 位：bit0=1号头…bit15=16号头；写当前组项会同步 MH_GROUP_MASK，
 * 整组循环在 MH_GROUP_BAGS 达到后自动切换到下一个非空且含在线头的组。 */
#define MH_GROUP_TABLE_BASE    0x30U
#define MH_GROUP_TABLE_NUM     8U

/* ── CAN 节点数据区 0x00C0~0x00FF（16 节点 × 4 寄存器） ───── */
#define MB_REG_NODE_BASE       0x00C0U
#define MB_REG_NODE_COUNT      0x0040U
#define NODE_REG_STATUS        0x00U
#define NODE_REG_GROUP         0x01U
#define NODE_REG_TARGET        0x02U
#define NODE_REG_WEIGHT        0x03U

/* ── 螺旋专属区 0x0100~0x013F ───────────────────────────────── */
#define MB_REG_SC_BASE         0x0100U
#define MB_REG_SC_COUNT        0x0040U
#define SC_WORK_MODE           0x00U /* 0 定量 1 称重 */
#define SC_MAIN_STATE          0x01U /* 主状态码（只读） */
#define SC_TIME_HI             0x02U /* 计时 uint32 0.001s 高字（只读） */
#define SC_TIME_LO             0x03U
#define SC_FEED_STAGE          0x04U /* 当前供料段（只读） */
#define SC_CUR_FREQ            0x05U /* 当前脉冲频率（只读） */
#define SC_PULSE_HI            0x06U /* 当前/剩余脉冲数 uint32（只读） */
#define SC_PULSE_LO            0x07U
#define SC_FAST_FREQ           0x08U /* 快加频率 Hz */
#define SC_MID_FREQ            0x09U /* 中加频率 Hz */
#define SC_SLOW_FREQ           0x0AU /* 慢加频率 Hz */
#define SC_PULSE_SET_HI        0x0BU /* 螺杆脉冲数 uint32 */
#define SC_PULSE_SET_LO        0x0CU
#define SC_PRE_FEED_DELAY_HI   0x0DU /* 加料前延时 uint32 ms */
#define SC_PRE_FEED_DELAY_LO   0x0EU
#define SC_INTERVAL_BAGS       0x0FU /* 加料间隔包数 */
#define SC_CORR_EN             0x10U /* 修正开关 */
#define SC_CORR_UP             0x11U /* 修正上限 0.1g */
#define SC_CORR_DOWN           0x12U /* 修正下限 0.1g */
#define SC_CORR_STRATEGY       0x13U /* 修正策略 */
#define SC_CLAMP_DELAY_HI      0x14U /* 夹袋延时 uint32 ms */
#define SC_CLAMP_DELAY_LO      0x15U
#define SC_RELEASE_DELAY_HI    0x16U /* 松袋延时 uint32 ms */
#define SC_RELEASE_DELAY_LO    0x17U
#define SC_RELEASE_EN          0x18U /* 松袋开关 */
#define SC_BOTTLE_OFF_DELAY_HI 0x19U /* 出瓶关延时 uint32 ms */
#define SC_BOTTLE_OFF_DELAY_LO 0x1AU
#define SC_ALLOW_UNLOAD_HI     0x1BU /* 允许卸料时间 uint32 ms */
#define SC_ALLOW_UNLOAD_LO     0x1CU
#define SC_ZERO_INTERVAL       0x1DU /* 清零间隔（包） */
#define SC_BEFORE_SET_DELAY_HI 0x1EU /* 定值前延时 uint32 ms */
#define SC_BEFORE_SET_DELAY_LO 0x1FU
#define SC_STIR_MODE           0x20U /* 0 间歇 1 长搅拌 */
#define SC_STIR_PERIOD_HI      0x21U /* 搅拌周期 uint32 ms */
#define SC_STIR_PERIOD_LO      0x22U
#define SC_STIR_RUN_HI         0x23U /* 搅拌运行时间 uint32 ms */
#define SC_STIR_RUN_LO         0x24U
#define SC_STIR_DUTY           0x25U /* 搅拌频率/占空 ‰ */
#define SC_PULSE_PER_REV       0x26U /* 每圈脉冲数 */
#define SC_AUTO_FEED_EN        0x27U /* 自动供料使能 */
#define SC_OUT_MIRROR          0x28U /* 输出状态镜像（只读） */
#define SC_LAST_WEIGHT         0x29U /* 最近一包重量（只读） */
#define SC_LAST_ERR            0x2AU /* 最近一包偏差（只读） */
#define SC_CORR_VALUE          0x2BU /* 本次修正量（只读） */
#define SC_CORR_CNT            0x2CU /* 修正次数（只读） */
#define SC_FEED_EN             0x2DU /* 供料使能/暂停 */
#define SC_LOCK_FLAGS          0x2EU /* 运行锁定标志（只读） */

/* ── 配方区 ─────────────────────────────────────────────────── */
#define MB_REG_SC_RECIPE_BASE  0x0200U /* 螺旋 20 组 × 40 寄存器 */
#define MB_REG_SC_RECIPE_NUM   20U
#define MB_REG_SC_RECIPE_LEN   40U
#define MB_REG_MH_RECIPE_BASE  0x0520U /* 多头 8 组 × 32 寄存器 */
#define MB_REG_MH_RECIPE_NUM   8U
#define MB_REG_MH_RECIPE_LEN   32U
#define MB_REG_EXT_END         0x061FU
#define MB_REG_RESERVED_END    0x0FFFU /* 0x0620~0x0FFF 预留只读 0 */

/* 状态字扩展位（配合 modbus.h ST_* 低 8 位） */
#define STF_STABLE      (1u << 8)  /* 称重稳定 */
#define STF_ZERO_DONE   (1u << 9)  /* 零点完成 */
#define STF_SETTLED     (1u << 10) /* 定值到达 */
#define STF_CLAMPING    (1u << 11) /* 夹袋中 */
#define STF_FEEDING     (1u << 12) /* 供料中 */
#define STF_STIRRING    (1u << 13) /* 搅拌中 */
#define STF_COMM_OK     (1u << 14) /* Modbus 通信正常 */
#define STF_CAN_ONLINE  (1u << 15) /* CAN 在线 */

#endif /* __MB_MAP_H */
