#!/usr/bin/env python3
"""
称重调试脚本：通过 Modbus RTU 读取称重诊断寄存器

用法：
    python tools/weigh_debug.py COM5
    python tools/weigh_debug.py            # 自动选第一个非蓝牙串口

读取内容（从站地址 1，115200 8N1）：
    4x16 状态字 | 4x17 重量(0.1g, 有符号) | 4x21/4x22 最近一帧 32 位原始数据
判读：
    4x21/4x22 随按压变化        → SPI 通路正常
    两者恒为 0x0000/0xFFFF      → SPI 无数据（CS/SCLK/模式问题）
    只有 4x22 低字节变化        → 帧偏移，需调读取时序
"""

import sys
import time

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    sys.exit("缺少 pyserial：python -m pip install --target %TEMP%\\pylib pyserial，"
             "运行时加 PYTHONPATH=%TEMP%\\pylib")

SLAVE = 1


def crc16_modbus(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return crc


def read_regs(ser, start: int, count: int):
    req = bytes([SLAVE, 0x03, start >> 8, start & 0xFF, count >> 8, count & 0xFF])
    req += crc16_modbus(req).to_bytes(2, "little")
    ser.reset_input_buffer()
    ser.write(req)
    resp = ser.read(5 + count * 2)
    if len(resp) < 5 or resp[1] & 0x80:
        return None
    return [(resp[3 + i * 2] << 8) | resp[4 + i * 2] for i in range(count)]


def pick_port():
    ports = [p for p in list_ports.comports() if "Bluetooth" not in p.description]
    if not ports:
        sys.exit("没有可用串口：请接 USB 转 RS-232（J3）或飞线 PA2/PA3 到 USB-TTL")
    return ports[0].device


def main():
    port = sys.argv[1] if len(sys.argv) > 1 else pick_port()
    print(f"打开 {port} @115200 8N1，从站 {SLAVE}")

    with serial.Serial(port, 115200, timeout=0.3) as ser:
        prev = None
        for n in range(30):
            rr = read_regs(ser, 0x10, 7)  # 4x16..4x22
            if rr is None:
                print(f"[{n:02d}] 无应答（检查接线/波特率/从站地址）")
                time.sleep(0.5)
                continue

            status, weight = rr[0], rr[1]
            dbg_hi, dbg_lo = rr[5], rr[6]
            raw = (dbg_hi << 16) | dbg_lo
            signed = weight - 0x10000 if weight & 0x8000 else weight
            mark = ""
            if prev is not None and raw != prev:
                mark = f"  <- 变化 {raw - prev:+d}"
            prev = raw

            print(f"[{n:02d}] 状态=0x{status:04X} 重量={signed / 10.0:8.1f}g "
                  f"原始=0x{raw:08X} ({raw:>10}){mark}")
            time.sleep(0.5)

    print("\n判读：原始值随按压变化=通路正常；恒 0 或 0xFFFFFFFF=SPI 无数据")


if __name__ == "__main__":
    main()
