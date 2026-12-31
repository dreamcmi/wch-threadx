# SPDX-License-Identifier: Apache-2.0
"""@file device.py
@brief 按示例的完整实例 ID 查询上游 Hub，校验协商速率和当前配置，不打开媒体设备。
"""
import ctypes as c
import struct
import sys
import time
from uuid import UUID

from . import CASES, check

HUB = UUID("f18a0e88-c30c-11d0-8815-00a0c906bed8")
# 键为实际总线速率、流接口号、备用设置、端点地址、最大包长、bInterval。
VIDEO_FPS = {("fs", 1, 1, 0x83, 64, 1): 1,
             ("fs", 1, 1, 0x83, 256, 1): 5,
             ("fs", 1, 1, 0x81, 256, 1): 5,
             ("hs", 1, 1, 0x81, 512, 3): 15}


def instance(case):
    return rf"USB\VID_1A86&PID_{CASES[case][3]:04X}\{CASES[case][1]}"


def profile(case, speed, data):
    """@brief 按实际等时端点匹配示例。小包全速口和高速口降速时使用不同视频参数。"""
    check(speed in ("fs", "hs"), "速率必须是 fs 或 hs")
    endpoints = descriptors(data)
    interval = 1 if speed == "fs" else 4
    result = dict(endpoints=[dict(interface=i, alt=a, address=hex(ep), max_packet=m, interval=b)
                            for i, a, ep, m, b in endpoints])
    if case == "video":
        fps = VIDEO_FPS.get((speed, *endpoints[0])) if len(endpoints) == 1 else None
        check(fps, f"视频等时端点不符 {endpoints}")
        result["fps"] = fps
    else:
        expected = {"loopback": [(0, 1, 0x02, 64, interval), (0, 1, 0x81, 64, interval)],
                    "audio": [(1, 1, 0x81, 64, interval)]}
        check(sorted(endpoints) == expected.get(case), f"等时端点不符 {endpoints}")
    return result


def descriptors(data):
    """@brief 完整遍历配置，拒绝越界、无所属接口和多事务端点。"""
    check(len(data) >= 9 and data[:2] == b"\x09\x02" and data[5] == 1 and
          int.from_bytes(data[2:4], "little") == len(data), "配置描述符无效")
    pos = 0
    interface = None
    endpoints = []
    while pos < len(data):
        check(pos + 2 <= len(data), "描述符头不完整")
        length, kind = data[pos:pos+2]
        check(length >= 2 and pos + length <= len(data), "描述符长度错误")
        d = data[pos:pos+length]
        if kind == 4:
            check(length >= 9, "接口描述符过短")
            interface = d[2], d[3]
        if kind == 5:
            check(interface is not None and length >= 7, "无效端点")
            if d[3] & 3 == 1:
                size = int.from_bytes(d[4:6], "little")
                check(0 < size <= 1024, "端点包长或每微帧事务数不符")
                endpoints.append((*interface, d[2], size, d[6]))
        pos += length
    return endpoints


def validate(case, speed, route, info, data):
    """@brief 读取连接信息中的速度字段，避免把 USBHS 控制器回落全速误判为高速。"""
    check(len(info) >= 35 and struct.unpack_from("<I", info, 31)[0] == 1, "设备未连接")
    check(struct.unpack_from("<HH", info, 12) == (0x1A86, CASES[case][3]), "VID/PID 不符")
    check(info[22] == 1, "设备未配置")
    actual = {1: "fs", 2: "hs"}.get(info[23], "unknown")
    check(actual == speed, f"实际速度 {actual}，期望 {speed}")
    parent, port = route
    return dict(instance=instance(case), speed=actual, upstream=parent, port=port,
                route="direct" if parent.startswith("ROOT_HUB") else "hub",
                **profile(case, speed, data))


def read_device(case, speed):
    """@brief 仅查指定示例实例和其父节点，通过两个 Hub IOCTL 读取连接和配置。"""
    if sys.platform != "win32":
        raise ValueError("设备测试要求 Windows")
    cfg = c.WinDLL("cfgmgr32", use_last_error=True)
    kernel = c.WinDLL("kernel32", use_last_error=True)
    D, P, W, B, ref = c.c_uint32, c.c_void_p, c.c_wchar_p, c.c_int, c.byref

    def bind(lib, name, result, *params):
        fn = getattr(lib, name)
        fn.restype, fn.argtypes = result, params
        return fn

    def cm(name, params, *args):
        status = bind(cfg, "CM_" + name, D, *params)(*args)
        if status:
            raise OSError(f"{instance(case)} / {name} 返回 0x{status:x}")

    node, parent, port = D(), D(), D()
    cm("Locate_DevNodeW", (P, W, D), ref(node), instance(case), 0)
    cm("Get_Parent", (P, D, D), ref(parent), node, 0)
    name = c.create_unicode_buffer(512)
    cm("Get_Device_IDW", (D, P, D, D), parent, name, len(name), 0)
    cm("Get_DevNode_Registry_PropertyW", (D, D, P, P, P, D), node, 0x1d,
       ref(D()), ref(port), ref(D(4)), 0)
    key = c.create_string_buffer(HUB.bytes_le)
    size = D()
    cm("Get_Device_Interface_List_SizeW", (P, P, W, D), ref(size), key, name.value, 0)
    paths = c.create_unicode_buffer(max(2, size.value))
    cm("Get_Device_Interface_ListW", (P, W, P, D, D), key, name.value, paths, len(paths), 0)
    found = [s for s in paths[:].split("\0") if s]
    check(len(found) == 1, "上游集线器不唯一")
    create = bind(kernel, "CreateFileW", P, W, D, D, P, D, D, P)
    close = bind(kernel, "CloseHandle", B, P)
    ioctl = bind(kernel, "DeviceIoControl", B, P, D, P, D, P, D, P, P)
    handle = create(found[0], 0x40000000, 3, None, 3, 0, None)
    if handle == P(-1).value:
        raise c.WinError(c.get_last_error())

    def query(code, initial, length):
        buf, done = c.create_string_buffer(initial, length), D()
        if not ioctl(handle, code, buf, len(buf), buf, len(buf), ref(done), None):
            raise c.WinError(c.get_last_error())
        return buf.raw[:done.value]

    def config(n):
        setup = struct.pack("<IBBHHH", port.value, 0x80, 6, 0x200, 0, n)
        return query(0x220410, setup, 12+n)[12:]

    try:
        info = query(0x220448, struct.pack("<I", port.value), 2048)
        header = config(9)
        if len(header) < 9:
            raise OSError("设备未返回完整配置头")
        size = int.from_bytes(header[2:4], "little")
        check(9 <= size <= 1024, "配置总长度超出测试范围")
        data = config(size)
    finally:
        close(handle)
    route = name.value.split("\\")[1], port.value
    return validate(case, speed, route, info, data), data


def probe(case, speed, route="any", wait=0):
    """@brief 等待枚举。速度、设备路径或端点不符立即拒绝，不自动改用其他设备。"""
    deadline = time.monotonic() + wait
    while True:
        try:
            info, data = read_device(case, speed)
            check(route in ("any", info["route"]), f"实际连接 {info['route']}，期望 {route}")
            return info, data
        except OSError:
            if time.monotonic() >= deadline:
                raise
            time.sleep(0.4)
