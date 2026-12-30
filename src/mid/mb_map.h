/**
 * @file  mb_map.h
 * @brief 双工艺 Modbus 扩展寄存器地址规划（零基寻址，4x 保持寄存器）
 *
 * 32 位数据占两个连续寄存器，高字在前；单位：重量 0.1 g（高精度 0.01 g）、
 * 时间 ms、频率 Hz、占空比 ‰。命令寄存器统一写 1 触发，执行结果见 0x0070~0x0073。
 *
 * ── Modbus RTU 通信寄存器映射总表（与 威纶通 HMI 双模式界面_提示词.txt 同步） ──
 * 地址：协议 PDU 零基地址；EasyBuilder Zero-based 直接填写十进制地址。
 * 功能码：FC03/04 读保持/输入寄存器（单次最多 64 个）；FC16 写多寄存器（最多 64 个）；
 *         FC06 写单寄存器；FC05 写单线圈；FC01/02 读线圈/离散输入。
 * 异常码：0x01 非法功能、0x02 地址/只读非法、0x03 数据越界（含命令值≠1）、
 *         0x04 模式不匹配、0x06 运行中禁止/忙。
 * 读写属性：R=只读；W=只写；R/W=可读写；CMD=命令（写1执行、读回0，不保持）；—=保留读0。
 * 32 位：高字在前；S16=有符号16位；U16=无符号16位；U32=32位无符号/有符号。
 * 写条件：扩展参数/配方/模式专属区需对应 device_type 且停机（否则 0x04/0x06）；
 *         旧参数 0x0000~0x000D 固件不拦运行写，但 HMI 必须锁定；命令区仅写1有效。
 *
 * ── 旧兼容区（0x0000~0x001F，由 modbus.c 实现，供旧 HMI/线圈使用） ──
 * 线圈 0x：0 蜂鸣器(电平) / 1 振门(电平) / 2 抖门(电平) / 3 启动(CMD) / 4 停止(CMD)
 *           / 5 复位(CMD) / 6 计数清零(CMD) / 7 参数保存(CMD) / 8 恢复默认(CMD)
 *           / 9 手动放料(CMD) / 10 去皮(CMD) / 11 砝码校准(CMD，用0x000D重量)；其余不支持。
 * 离散输入 1x：0 SN1 / 1 SN2 / 2 运行中 / 3 就绪 / 4 报警 / 5 参数未保存 / 6~7 预留。
 * 保持寄存器 4x：
 *   0 目标重量(0.1g) / 1 上偏(0.1g) / 2 下偏(0.1g) / 3 减速点(0.1g)
 *   4 主振快加(‰) / 5 主振中加(‰) / 6 主振慢加(‰) / 7 补料振动(‰)
 *   8 称斗开门(ms) / 9 关门稳定/取零延时(ms) / 10 重量补偿(S16 0.01g)
 *   11 步进速度(pps) / 12 步进点动步数 / 13 砝码校准重量(0.1g)  ← 0~13 可写
 *   14~15 保留(读0) / 16 旧兼容状态字(bit0~7 ST_*) / 17 旧重量(S16 0.1g)
 *   18 旧累计包数(U16) / 19 旧报警码 / 20 旧固件版本 / 21~22 原始帧诊断
 *   23 保留(读0) / 24~27 ADC0~ADC3 反馈电压(mV) / 28~31 保留(读0)
 *
 * ── 公共扩展区 0x0020~0x003F ──
 *   0x0020 device_type(R) / 0x0021 完整状态字(R) / 0x0022 模式状态码(R)
 *   0x0023 故障码(R) / 0x0024 故障位低(R) / 0x0025 故障位高(R) / 0x0026 称重标志(R)
 *   0x0027/28 重量32 int32 0.01g 高/低字(R) / 0x0029/2A 累计包数32 uint32 高/低字(R)
 *   0x002B 当前配方号(R) / 0x002C 校准状态(R) / 0x002D 串口配置(R/W 0~2，停机)
 *   0x002E 固件主版本(R=0x0103) / 0x002F 构建号(R=0x0003)
 *   0x0030 CRC错误计数(R) / 0x0031 异常帧计数(R)
 *   0x0032 通信策略(R/W 0/1) / 0x0033 通信超时(R/W 100~60000ms)
 *   0x0034 复位原因(R=0) / 0x0035 日志事件(R=0) / 0x0036 存储版本(R=0x0100)
 *   0x0037 参数CRC(R=0) / 0x0038 站号覆盖(R/W 0~247，停机，仅运行期) / 0x0039~3F 保留
 *   状态字 0x0021：bit0 RUN / bit1 READY / bit2 ALARM / bit3 WEIGH_OK / bit4 DIRTY
 *     bit5 PWM / bit6 STEP / bit7 DOOR / bit8 STABLE / bit9 ZERO_DONE / bit10 SETTLED
 *     bit11~13 预留未置位 / bit14 COMM_OK / bit15 CAN_ONLINE(仅模式0)
 *   故障码 0x0023：0无 / 2称重异常 / 3称重过载类 / 5加料放料超时无料 / 6通信超时停机
 *     / 7 CAN掉线停机 / 12急停锁存；故障位 0x0024：bit0=2,bit1=3,bit3=5,bit4=6,bit5=7,bit8=急停。
 *
 * ── 命令区 0x0040~0x005F（全部 CMD，写1触发，读回0） ──
 *   0x0040 启动 / 0x0041 停止 / 0x0042 急停 / 0x0043 复位清报警 / 0x0044 清零去皮
 *   0x0045 清累计 / 0x0046 清料 / 0x0047 手动放料(仅模式0) / 0x0048 保存参数
 *   0x0049 恢复默认 / 0x004A 零点校准 / 0x004B 砝码校准(用0x000D) / 0x004C 切换模式(目标0x0076)
 *   0x004D 应用配方(目标0x0077) / 0x004E 保存配方(目标0x0077) / 0x004F 读取配方(目标0x0077)
 *   0x0050~0x0057 多头专属(仅模式0)：单头放料(目标0x0078)/全部放料/编组放料(目标0x0079)/
 *     循环放料启停/整组循环启停/同时按序启停/连机测试启停/空包运行启停
 *   0x0058~0x005E 螺旋专属(仅模式1)：供料使能暂停/搅拌手动启停/设定确认(保存)/
 *     手动夹袋/手动松袋/手动卸料/自动供料启停
 *   0x005F 保留(未定义，返回结果码8)
 *   写值≠1 返回异常0x03；模式不符 0x04；运行中禁写 0x06。
 *
 * ── 命令握手/目标参数区 0x0070~0x007F ──
 *   0x0070 最后命令地址(R) / 0x0071 结果码(R) / 0x0072 成功命令序号(R) / 0x0073 命令忙(R)
 *   0x0074 上电次数(R) / 0x0075 协议版本(R=0x0200) / 0x0076 目标类型(R/W 0/1)
 *   0x0077 目标配方号(R/W 0~20，有效1~8多头/1~20螺旋) / 0x0078 目标头号(R/W 1~16)
 *   0x0079 目标编组号(R/W 0~7) / 0x007A~7F 保留
 *   结果码 0x0071：0成功/1运行中/2模式不匹配/3越界/4未就绪/5忙/6 Flash失败/7条件不满足/8其他。
 *   HMI 握手：写命令前记 0x0070/0x0072，写后轮询 0x0070/0x0071/0x0072，超时 1~1.5s 报警。
 *
 * ── 多头专属区 0x0080~0x00BF（0x0080 + MH 偏移；写参数仅模式0且停机） ──
 *   0x0080 子模式 / 0x0081 单粒重量0.1g / 0x0082 数粒间隔ms / 0x0083 计数时间ms(预留)
 *   0x0084 主振中心频率Hz / 0x0085 清料速度‰ / 0x0086 减速频率调整Hz / 0x0087 最慢震动Hz
 *   0x0088 补料中心频率Hz(预留) / 0x0089 补料周期振动 / 0x008A 补料停振延时ms / 0x008B 补料振动时间ms
 *   0x008C 放料方式0~6 / 0x008D 当前编组号0~7 / 0x008E 当前编组掩码16位 / 0x008F 组内目标包数
 *   0x0090 堵料阈值0.1g / 0x0091 堵料时间ms / 0x0092 无料时间ms / 0x0093 无料变化阈值0.1g
 *   0x0094 送放料完成延时ms / 0x0095 送放料完成时长ms / 0x0096 间隔放料延时ms / 0x0097 称斗关门延时ms
 *   0x0098 下料通道时间ms / 0x0099 集料时间ms / 0x009A 预放料开门时间ms / 0x009B 预放料关门时间ms
 *   0x009C 开门力度‰(预留) / 0x009D 上电称斗门状态(预留) / 0x009E 停止允许下料 / 0x009F 自动放料
 *   0x00A0 下料请求模式(预留) / 0x00A1 脚踏使能 / 0x00A2 发送到料信号模式(预留)
 *   0x00A3 连机测试 / 0x00A4 空包运行 / 0x00A5 包装机信号(R) / 0x00A6 放料子状态(R)
 *   0x00A7 CAN在线位图(R) / 0x00A8 本节点号(R) / 0x00A9 本节点角色(R) / 0x00AA 心跳周期ms
 *   0x00AB 掉线计数(R) / 0x00AC 离线策略 / 0x00AD 在线节点数(R) / 0x00AE 本次放料结果重量0.1g(R)
 *   0x00AF 上次偏差0.1g(R) / 0x00B0~0x00B7 8组称头成员掩码表(16位/组) / 0x00B8~0x00BF 保留
 *   CAN 节点数据 0x00C0~0x00FF（16节点×4）：0x00C0+(n-1)*4+0 状态/+1 编组/+2 目标/+3 当前重量(R)。
 *   节点区状态/编组/目标当前仅写 RAM，未接入控制；当前重量只读。
 *
 * ── 螺旋专属区 0x0100~0x013F（0x0100 + SC 偏移；写参数仅模式1且停机） ──
 *   0x0100 工作模式0定量/1称重 / 0x0101 主状态0停止1稳定2零点3定值4夹袋5供料6搅拌7卸料(R)
 *   0x0102/03 周期计时 uint32 ms 高/低字(R) / 0x0104 当前供料段(R) / 0x0105 当前脉冲频率Hz(R)
 *   0x0106/07 当前剩余脉冲 uint32 高/低字(R) / 0x0108/09/0A 快/中/慢频率Hz
 *   0x010B/0C 目标脉冲数 uint32 高/低字 / 0x010D/0E 加料前延时 uint32 ms 高/低字
 *   0x010F 加料间隔包数 / 0x0110 修正开关 / 0x0111/12 修正上/下限0.1g / 0x0113 修正策略
 *   0x0114/15 夹袋延时 uint32 ms / 0x0116/17 松袋延时 uint32 ms / 0x0118 松袋开关
 *   0x0119/1A 出瓶关延时 uint32 ms / 0x011B/1C 允许卸料时间 uint32 ms / 0x011D 清零间隔包
 *   0x011E/1F 定值前延时 uint32 ms / 0x0120 搅拌模式 / 0x0121/22 搅拌周期 uint32 ms
 *   0x0123/24 搅拌运行时间 uint32 ms / 0x0125 搅拌占空‰ / 0x0126 每圈脉冲数
 *   0x0127 自动供料使能 / 0x0128 输出镜像(R) / 0x0129 最近重量0.1g(R) / 0x012A 最近偏差S16(R)
 *   0x012B 本次修正量(R) / 0x012C 修正次数(R) / 0x012D 供料使能暂停 / 0x012E 锁定标志(R)
 *   0x012F~0x013F 保留(R=0)
 *   输出镜像 0x0128：bit0夹袋/bit1松袋/bit2卸料/bit3供料/bit4运行/bit5搅拌/bit6步进/bit7报警。
 *   锁定标志 0x012E：bit0运行/bit1夹袋/bit2供料/bit3搅拌/bit4报警/bit5步进。
 *
 * ── 配方区 0x0200~0x061F（按模式归属，停机可写，运行中 0x06，模式错 0x04） ──
 *   螺旋 0x0200~0x051F：20组×40；组内偏移：
 *     0x00 marker(0xA55A) / 0x01 版本(0x0100) / 0x02 目标重量0.1g / 0x03 工作模式
 *     0x04~06 快/中/慢频率 / 0x07/08 目标脉冲32 / 0x09/0A 加料前延时32 / 0x0B 间隔包数
 *     0x0C 修正开关 / 0x0D/0E 修正上/下限 / 0x0F 修正策略 / 0x10/11 夹袋延时32
 *     0x12/13 松袋延时32 / 0x14 松袋开关 / 0x15/16 出瓶关延时32 / 0x17/18 允许卸料32
 *     0x19 清零间隔 / 0x1A/1B 定值前延时32 / 0x1C 搅拌模式 / 0x1D/1E 搅拌周期32
 *     0x1F/20 搅拌运行时间32 / 0x21 搅拌占空 / 0x22 上偏 / 0x23 下偏 / 0x24 减速点
 *     0x25 每圈脉冲数 / 0x26 自动供料 / 0x27 保留
 *   多头 0x0520~0x061F：8组×32；组内偏移：
 *     0x00 marker / 0x01 版本 / 0x02 目标重量 / 0x03 上偏 / 0x04 下偏 / 0x05 减速点
 *     0x06~08 主振快/中/慢占空 / 0x09 补料振动占空 / 0x0A 子模式 / 0x0B 单粒重量
 *     0x0C 数粒间隔 / 0x0D 计数时间 / 0x0E 主振中心频率 / 0x0F 清料速度 / 0x10 减速频率调整
 *     0x11 最慢震动 / 0x12 补料中心频率 / 0x13 补料周期开关 / 0x14 补料停振延时 / 0x15 补料振动时间
 *     0x16 放料方式 / 0x17 堵料阈值 / 0x18 无料时间 / 0x19 编组掩码 / 0x1A 组内目标包数 / 0x1B~1F 保留
 *   0x0620~0x0FFF 预留只读 0，写异常 0x02。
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
