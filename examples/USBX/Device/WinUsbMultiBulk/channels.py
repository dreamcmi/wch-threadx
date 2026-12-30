# SPDX-License-Identifier: Apache-2.0
"""@file channels.py
@brief 用 Windows 自带 WinUSB 同时读写七对批量端点，逐字节核对回显。
"""
import argparse
from contextlib import contextmanager, ExitStack
import ctypes as c
from pathlib import Path
import random
import struct
import sys

if sys.platform == "win32":
    # 复用设备枚举和重叠 I/O，仅用本例的序列号、管道表与传输长度。
    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "Performance" / "ThroughputBench"))
    import windows_usb as win

INSTANCE = r"USB\VID_1A86&PID_FE64\WCHWUSB701"
CHANNELS = range(1, 8)
MAX_BYTES = 1024 * 1024


def check_pipes(interface):
    """@brief 只接受包含七对同号批量端点的单接口配置，返回最大包长。"""
    get = win.bind(win.usb, "WinUsb_GetDescriptor", win.B, win.P, win.U, win.U,
                   c.c_ushort, win.P, win.D, win.P)
    data = c.create_string_buffer(116)
    used = win.D()
    win.check(get(interface, 2, 0, 0, data, len(data), win.ref(used)))
    cfg = data.raw[:used.value]
    if (len(cfg) != len(data) or cfg[:6] != bytes.fromhex("09 02 74 00 01 01")
            or cfg[9:15] != bytes.fromhex("09 04 00 00 0e ff")):
        raise OSError("设备配置与七路 WinUSB 固件不符")
    packet = int.from_bytes(cfg[22:24], "little")
    expected = {i | direction for i in CHANNELS for direction in (0, 0x80)}
    for length, kind, address, attr, size, _ in struct.iter_unpack("<BBBBHB", cfg[18:]):
        if ((length, kind, attr, size) != (7, 5, 2, packet) or
                packet not in (64, 512) or address not in expected):
            raise OSError(f"批量端点 0x{address:02X} 配置不符")
        expected.remove(address)
        # PIPE_TRANSFER_TIMEOUT，未读完的请求由 Request.close 取消并回收。
        win.check(win.policy(interface, address, 3, 4, win.ref(win.D(win.TIMEOUT))))
    return packet


@contextmanager
def connect():
    """@brief 独占打开本例的唯一设备。退出时先释放 WinUSB 接口，再关闭文件。"""
    if sys.platform != "win32":
        raise OSError("请在 Windows 上运行")
    paths = win.paths(win.GUIDS["winusb"], INSTANCE)
    if len(paths) != 1:
        raise OSError(f"找到 {len(paths)} 个匹配接口，请核对 P2 和七路 WinUSB 固件")
    with win.opened(paths[0]) as file, ExitStack() as cleanup:
        interface = win.P()
        win.check(win.initialize(file, win.ref(interface)))
        cleanup.callback(win.free, interface)
        packet = check_pipes(interface)
        yield win.Device(file, interface, "winusb"), packet


def exchange(dev, messages):
    """@brief 按通道号发送字节串，返回各路收到的内容。先挂全部读，再提交全部写。"""
    if not messages or any(i not in CHANNELS or not 1 <= len(b) <= MAX_BYTES
                           for i, b in messages.items()):
        raise ValueError("通道号为 1～7，每路长度为 1～1048576 字节")
    received = {i: bytearray(len(b)) for i, b in messages.items()}
    with ExitStack() as cleanup:
        requests = []
        for sending, buffers in ((False, received), (True, messages)):
            for i, buf in buffers.items():
                address = i if sending else 0x80 | i
                req = win.Request(dev, sending, pipe=address)
                cleanup.callback(req.close)
                req.submit(bytearray(buf) if sending else buf, 0, len(buf))
                requests.append((address, req))
        for address, req in requests:
            try:
                req.finish()
            except OSError as exc:
                raise OSError(f"端点 0x{address:02X} 传输失败，{exc}") from exc
    return received


def main():
    """@brief 默认同时试七路，也可指定一路发送十六进制数据。"""
    parser = argparse.ArgumentParser(description="WinUSB 七路批量回显，默认每路发送 513 字节")
    parser.add_argument("--channel", type=int, choices=CHANNELS, help="只操作指定通道")
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--size", type=int, default=513, help="每路生成的字节数，1～1048576")
    group.add_argument("--hex", help='原样发送十六进制字节，例如 "00 41 0D FF"')
    args = parser.parse_args()
    selected = [args.channel] if args.channel else CHANNELS
    if args.hex is not None:
        try:
            data = bytes.fromhex(args.hex)
        except ValueError:
            parser.error("--hex 需要十六进制字节")
        messages = {i: data for i in selected}
    else:
        if not 1 <= args.size <= MAX_BYTES:
            parser.error("--size 超出 1～1048576")
        messages = {i: bytes([i]) + random.Random(i).randbytes(args.size - 1) for i in selected}
    try:
        with connect() as (dev, packet):
            print(f"WinUSB  7 对批量端点  最大包长 {packet} B")
            result = exchange(dev, messages)
        for i, data in result.items():
            if data != messages[i]:
                offset = next(j for j, b in enumerate(data) if b != messages[i][j])
                raise OSError(f"通道 {i} 偏移 {offset}，期望 {messages[i][offset]:02X}，收到 {data[offset]:02X}")
            preview = data[:16].hex(" ").upper() + (" …" if len(data) > 16 else "")
            print(f"通道 {i}  0x{i:02X} → 0x{0x80 | i:02X}  {len(data)} B  一致  {preview}")
    except (OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
