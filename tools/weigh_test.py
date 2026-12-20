#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
CS5551 电子秤终端测试 / 校准脚本（SWD 通道，无需串口）

功能：
  1. 实时显示克数（空秤去皮 + 砝码标定后）
  2. 交互按键：t=去皮  c=砝码标定  s=显示标定参数  q=退出
  3. 标定结果存到 tools/weigh_cal.json，下次自动加载
  4. 打印的 zero / scale_q8 与固件 weigh_cal_t 完全一致，可直接通过
     Modbus 写进板子（4x13 写砝码 0.1g → 线圈 0x11 标定）

原理：固件 src/bsp/weigh.c 维护诊断变量（g_weigh_hist 等），本脚本用 ST-Link
SWD 热插拔读直接取 RAM，不打断 MCU 运行。变量地址每次编译都会变，所以运行时
用 arm-none-eabi-nm 从 ELF 自动解析符号，不写死地址。

用法：
  python tools/weigh_test.py               # 连续刷新，按 q 退出
  python tools/weigh_test.py -n 30         # 采 30 次后退出
  python tools/weigh_test.py --tare        # 启动前先空秤去皮
  python tools/weigh_test.py --cal 100     # 空秤 + 100g 砝码，一次性标定
"""

import os
import sys
import glob
import json
import time
import struct
import tempfile
import subprocess

try:
    import msvcrt  # Windows 下非阻塞按键
except ImportError:
    msvcrt = None

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(HERE)
DEFAULT_ELF = os.path.join(PROJECT, ".pio", "build", "genericSTM32F103C8", "firmware.elf")
CAL_FILE = os.path.join(HERE, "weigh_cal.json")

FULL_SCALE = float(1 << 30)  # bit[31:1] 满量程 = 2^30，对应 ±1.0 FS
SPARK = "▁▂▃▄▅▆▇█"


# ── 外部工具与符号解析 ────────────────────────────────────────
def find_tool(*patterns):
    """按候选路径/通配符查找可执行文件"""
    for pattern in patterns:
        hits = glob.glob(os.path.expandvars(pattern))
        if hits:
            return hits[0]
    return None


def resolve_symbols(elf_path, names):
    """用 nm 解析 ELF 符号表，返回 {符号名: 地址}"""
    home = os.environ.get("USERPROFILE", "")
    nm = find_tool(os.path.join(home, ".platformio", "packages",
                                "toolchain-gccarmnoneeabi", "bin", "arm-none-eabi-nm.exe"),
                   os.path.join(home, ".platformio", "packages",
                                "toolchain-gccarmnoneeabi", "bin", "arm-none-eabi-nm"))
    if not nm:
        sys.exit("找不到 arm-none-eabi-nm，请确认 PlatformIO 工具链已安装")

    out = subprocess.run([nm, elf_path], capture_output=True, text=True).stdout
    table = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[2] in names:
            table[parts[2]] = int(parts[0], 16)
    missing = names - set(table)
    if missing:
        sys.exit("ELF 缺少符号：%s（请确认固件含 weigh.c 的诊断变量）" % ", ".join(sorted(missing)))
    return table


def read_ram(cli, base, size):
    """SWD 热插拔读 RAM，返回 bytes（失败返回 None）"""
    tmp = os.path.join(tempfile.gettempdir(), "weigh_test_ram.bin")
    if os.path.exists(tmp):
        os.remove(tmp)
    subprocess.run([cli, "-c", "port=SWD", "mode=hotplug",
                    "-u", "0x%08X" % base, "0x%X" % size, tmp],
                   capture_output=True)
    if not os.path.exists(tmp):
        return None
    with open(tmp, "rb") as f:
        return f.read()


# ── 帧解析 ────────────────────────────────────────────────────
def parse_vals(raw, hist_off):
    """解析 16 帧环形缓冲，返回 31 位有符号原始码列表"""
    vals = []
    for k in range(16):
        off = hist_off + k * 5
        word = struct.unpack(">I", raw[off + 1:off + 5])[0]  # rx[1..4] 为 32 位结果
        signed = word - (1 << 32) if word & 0x80000000 else word
        vals.append(signed >> 1)                             # 丢 bit0 通道位
    return vals


def sample_avg(cli, base, size, hist_off, rounds=1):
    """多次采样求平均，用于去皮/标定，比单次 160ms 窗口更稳"""
    total, count = 0, 0
    for _ in range(rounds):
        raw = read_ram(cli, base, size)
        if raw and len(raw) >= size:
            vals = parse_vals(raw, hist_off)
            total += sum(vals)
            count += len(vals)
        time.sleep(0.08)
    return total // count if count else None


# ── 标定参数读写与换算 ────────────────────────────────────────
def load_cal():
    if not os.path.exists(CAL_FILE):
        return {}
    try:
        with open(CAL_FILE, "r", encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def save_cal(cal):
    with open(CAL_FILE, "w", encoding="utf-8") as f:
        json.dump(cal, f, ensure_ascii=False, indent=2)


def raw_to_grams(raw, cal):
    """与固件 weigh_grams() 同算法：0.1 g 单位整数运算，避免浮点误差"""
    if not cal or "zero" not in cal or not cal.get("scale_q8"):
        return None
    g01 = (raw - cal["zero"]) * 10 * 256 // cal["scale_q8"]
    return g01 / 10.0


def do_tare(cli, base, size, hist_off, cal):
    """空秤去皮：把当前平均码记为零点，保留已有比例"""
    raw = sample_avg(cli, base, size, hist_off, rounds=5)
    if raw is None:
        print("去皮失败：SWD 读取异常")
        return cal
    cal = dict(cal)
    cal["zero"] = raw
    save_cal(cal)
    print("去皮完成：zero = %d（空秤平均码）" % raw)
    if not cal.get("scale_q8"):
        print("提示：还没有标定比例，请放上砝码后按 c 标定")
    return cal


def do_calibrate(cli, base, size, hist_off, cal, ref_g):
    """砝码标定：scale_q8 = (码差 / 砝码0.1g数) × 256，与固件一致"""
    if "zero" not in cal:
        print("请先空秤去皮（按 t）再标定")
        return cal
    raw = sample_avg(cli, base, size, hist_off, rounds=5)
    if raw is None:
        print("标定失败：SWD 读取异常")
        return cal

    ref_g01 = int(round(ref_g * 10))
    span = raw - cal["zero"]
    if span <= 0:
        print("标定失败：读数没有变大（span=%d），检查砝码是否放上/传感器方向" % span)
        return cal

    cal = dict(cal)
    cal["scale_q8"] = span * 256 // ref_g01
    cal["ref_g"] = ref_g
    save_cal(cal)
    print("标定完成：砝码 %.1f g，码差 %d，scale_q8 = %d（约 %.1f 码/g）"
          % (ref_g, span, cal["scale_q8"], cal["scale_q8"] / 256.0))
    return cal


def show_cal(cal):
    if not cal:
        print("尚未标定")
        return
    print("当前标定：zero=%s  scale_q8=%s  砝码=%sg"
          % (cal.get("zero"), cal.get("scale_q8"), cal.get("ref_g", "?")))
    if cal.get("zero") is not None and cal.get("scale_q8"):
        print("  固件等价参数 → weigh_cal_t{ magic=0x43414C32, zero=%d, scale_q8=%d }"
              % (cal["zero"], cal["scale_q8"]))


def poll_key():
    if msvcrt and msvcrt.kbhit():
        return msvcrt.getwch().lower()
    return ""


# ── 主流程 ────────────────────────────────────────────────────
def main():
    elf, count, interval = DEFAULT_ELF, 0, 0.3
    do_tare_flag, cal_arg = False, None
    argv, i = sys.argv[1:], 0
    while i < len(argv):
        a = argv[i]
        if a == "--elf":
            elf = argv[i + 1]; i += 2
        elif a in ("-n", "--count"):
            count = int(argv[i + 1]); i += 2
        elif a in ("-i", "--interval"):
            interval = float(argv[i + 1]); i += 2
        elif a == "--tare":
            do_tare_flag = True; i += 1
        elif a == "--cal":
            cal_arg = float(argv[i + 1]); i += 2
        elif a in ("-h", "--help"):
            print(__doc__); return
        else:
            sys.exit("未知参数：%s（-h 查看用法）" % a)

    cli = find_tool(
        os.path.join(os.environ.get("ProgramFiles", ""), "STMicroelectronics",
                     "STM32Cube", "**", "STM32_Programmer_CLI.exe"),
        r"C:\apps\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe",
    )
    if not cli:
        sys.exit("找不到 STM32_Programmer_CLI.exe")

    sym = resolve_symbols(elf, {"g_weigh_hist", "g_weigh_hist_idx", "g_weigh_chk"})
    hist_addr, idx_addr, chk_addr = sym["g_weigh_hist"], sym["g_weigh_hist_idx"], sym["g_weigh_chk"]

    lo = min(hist_addr, idx_addr, chk_addr)
    hi = max(hist_addr + 80, idx_addr + 1, chk_addr + 28)
    base = lo & ~0xF
    size = ((hi - base) + 3) // 4 * 4
    hist_off = hist_addr - base

    # 首次读取：确认 ADC 已使能（SYS_CONF1.D16 = ADCPDN）
    first = read_ram(cli, base, size)
    if not first:
        sys.exit("SWD 读取失败：ST-Link 是否连接 / 是否被其它程序占用？")
    sys_conf1 = struct.unpack("<I", first[chk_addr - base + 8:chk_addr - base + 12])[0]
    if not (sys_conf1 & 0x00010000):
        print("警告：SYS_CONF1=0x%08X，ADCPDN 未置 1，ADC 可能未使能" % sys_conf1)

    cal = load_cal()
    show_cal(cal)

    if do_tare_flag:
        cal = do_tare(cli, base, size, hist_off, cal)
    if cal_arg is not None:
        print("请在秤盘上放好 %.1f g 砝码…" % cal_arg)
        time.sleep(1.5)
        cal = do_calibrate(cli, base, size, hist_off, cal, cal_arg)

    print("\n按键：t=去皮  c=砝码标定  s=参数  q=退出")
    print("%8s %10s %10s %7s  %s" % ("time(s)", "raw", "gram", "pp", "trend"))
    print("-" * 74)

    t0, n, hist_g = time.time(), 0, []
    try:
        while True:
            raw = read_ram(cli, base, size)
            if not raw or len(raw) < size:
                time.sleep(interval)
                continue

            vals = parse_vals(raw, hist_off)
            avg = sum(vals) // len(vals)
            pp = max(vals) - min(vals)
            grams = raw_to_grams(avg, cal)

            hist_g = (hist_g + [grams if grams is not None else 0.0])[-30:]
            span = max(hist_g) - min(hist_g)
            trend = "".join(SPARK[min(7, int((v - min(hist_g)) / span * 7)) if span else 0]
                            for v in hist_g[-30:])

            g_text = "%7.1f g" % grams if grams is not None else "   未标定"
            print("%8.1f %10d %10s %7d  %s" % (time.time() - t0, avg, g_text, pp, trend))

            n += 1
            if count and n >= count:
                break

            # ── 非阻塞按键处理 ──
            key = poll_key()
            if key == "q":
                break
            if key == "t":
                cal = do_tare(cli, base, size, hist_off, cal)
            elif key == "c":
                try:
                    ref = float(input("砝码克数(g)：").strip())
                except ValueError:
                    print("输入无效，已忽略")
                    continue
                cal = do_calibrate(cli, base, size, hist_off, cal, ref)
            elif key == "s":
                show_cal(cal)

            time.sleep(interval)
    except KeyboardInterrupt:
        pass

    print("\n结束，共 %d 次采样。" % n)
    show_cal(cal)


if __name__ == "__main__":
    main()
