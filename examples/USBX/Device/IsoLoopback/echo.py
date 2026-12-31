# SPDX-License-Identifier: Apache-2.0
## @file echo.py
# @brief 在 Windows 上通过 WinUSB 等时端点发送 64 包，逐包核对回显。
import ctypes as c
import json
import os
import sys
from contextlib import ExitStack
from ctypes.wintypes import BOOL, DWORD, HANDLE, LPCWSTR
from uuid import UUID

GUID = UUID("EB7A6411-FD42-420B-A2F2-48D630F82CAC")
INSTANCE = r"USB\VID_1A86&PID_FE32\WCHISO001"
SIZE, COUNT, MARGIN = 64, 64, 16
FRAMES = COUNT + 2 * MARGIN


class Overlapped(c.Structure):
    _fields_ = [("Internal", c.c_size_t), ("InternalHigh", c.c_size_t),
                ("Offset", DWORD), ("OffsetHigh", DWORD), ("hEvent", HANDLE)]


class Pipe(c.Structure):
    _fields_ = [("Type", DWORD), ("Id", c.c_ubyte), ("PacketSize", c.c_ushort),
                ("Interval", c.c_ubyte), ("BytesPerInterval", DWORD)]


class Packet(c.Structure):
    _fields_ = [("Offset", DWORD), ("Length", DWORD), ("Status", DWORD)]


## @brief 为 32 位和 64 位 Python 声明句柄、缓冲指针和返回类型。
def bind(fn, *args, result=BOOL):
    fn.argtypes, fn.restype = args, result
    return fn


def check(ok):
    if not ok:
        raise c.WinError(c.get_last_error())


## @brief 同时按接口 GUID 和包含序列号的实例 ID 筛选当前在线的设备。
def device_path():
    cm = c.WinDLL("cfgmgr32", use_last_error=True)
    size = bind(cm.CM_Get_Device_Interface_List_SizeW, c.POINTER(DWORD), c.c_void_p,
                LPCWSTR, DWORD, result=DWORD)
    get = bind(cm.CM_Get_Device_Interface_ListW, c.c_void_p, LPCWSTR, c.c_wchar_p,
               DWORD, DWORD, result=DWORD)
    guid = c.create_string_buffer(GUID.bytes_le)
    n = DWORD()
    for _ in range(3):
        status = size(c.byref(n), guid, INSTANCE, 0)
        if status:
            break
        buf = c.create_unicode_buffer(n.value)
        status = get(guid, INSTANCE, buf, n, 0)
        if status != 0x1A:  # CR_BUFFER_SMALL，插拔时列表长度可能变化。
            break
    if status:
        raise OSError(f"枚举设备失败，CONFIGRET=0x{status:x}")
    paths = buf[:].rstrip("\0").split("\0") if buf.value else []
    if len(paths) != 1:
        raise OSError(f"找到 {len(paths)} 个 {INSTANCE} 接口，请只连接一块运行 IsoLoopback 的板")
    return paths[0]


## @brief 按同一 USB 帧号预约读写。前后各多读 16 帧，允许设备先发送零长包。
def exchange(payload, rx, packets):
    kernel = c.WinDLL("kernel32", use_last_error=True)
    usb = c.WinDLL("winusb", use_last_error=True)
    ptr, byte = c.c_void_p, c.c_ubyte
    open_file = bind(kernel.CreateFileW, LPCWSTR, DWORD, DWORD, ptr, DWORD, DWORD, HANDLE,
                     result=HANDLE)
    event = bind(kernel.CreateEventW, ptr, BOOL, BOOL, LPCWSTR, result=HANDLE)
    close = bind(kernel.CloseHandle, HANDLE)
    wait = bind(kernel.WaitForSingleObject, HANDLE, DWORD, result=DWORD)
    cancel = bind(kernel.CancelIoEx, HANDLE, ptr)
    initialize = bind(usb.WinUsb_Initialize, HANDLE, ptr)
    free = bind(usb.WinUsb_Free, HANDLE)
    select = bind(usb.WinUsb_SetCurrentAlternateSetting, HANDLE, byte)
    query = bind(usb.WinUsb_QueryPipeEx, HANDLE, byte, byte, ptr)
    register = bind(usb.WinUsb_RegisterIsochBuffer, HANDLE, byte, ptr, DWORD, ptr)
    unregister = bind(usb.WinUsb_UnregisterIsochBuffer, HANDLE)
    current = bind(usb.WinUsb_GetCurrentFrameNumber, HANDLE, ptr, ptr)
    read = bind(usb.WinUsb_ReadIsochPipe, HANDLE, DWORD, DWORD, ptr, DWORD, ptr, ptr)
    write = bind(usb.WinUsb_WriteIsochPipe, HANDLE, DWORD, DWORD, ptr, ptr)
    result = bind(usb.WinUsb_GetOverlappedResult, HANDLE, ptr, ptr, BOOL)

    tx = c.create_string_buffer(payload, len(payload))
    interface, in_buf, out_buf = HANDLE(), HANDLE(), HANDLE()
    with ExitStack() as cleanup:
        # 读写权限、共享读写、OPEN_EXISTING、FILE_FLAG_OVERLAPPED。
        file = open_file(device_path(), 0xC0000000, 3, None, 3, 0x40000000, None)
        check(file != HANDLE(-1).value)
        cleanup.callback(close, file)
        check(initialize(file, c.byref(interface)))
        cleanup.callback(free, interface)
        check(select(interface, 1))
        cleanup.callback(lambda: check(select(interface, 0)))
        for index, address, buf, handle in ((0, 0x02, tx, out_buf), (1, 0x81, rx, in_buf)):
            pipe = Pipe()
            check(query(interface, 1, index, c.byref(pipe)))
            if (pipe.Type, pipe.Id, pipe.BytesPerInterval) != (1, address, SIZE):
                raise OSError(f"Alt 1 端点 0x{address:02x} 与固件描述符不符")
            check(register(interface, address, buf, len(buf), c.byref(handle)))
            cleanup.callback(lambda h=handle: check(unregister(h)))

        incoming, outgoing = Overlapped(), Overlapped()
        for op in (incoming, outgoing):
            op.hEvent = event(None, True, False, None)
            check(op.hEvent)
            cleanup.callback(close, op.hEvent)

        frame, transferred = DWORD(), DWORD()
        check(current(interface, c.byref(frame), c.byref(c.c_longlong())))
        start_in, start_out = DWORD(frame.value + 32), DWORD(frame.value + 32 + MARGIN)
        pending = []
        try:
            for fn, args, op in (
                (read, (in_buf, 0, len(rx), c.byref(start_in), FRAMES, packets), incoming),
                (write, (out_buf, 0, len(tx), c.byref(start_out)), outgoing),
            ):
                # 先记录请求，避免提交期间按 Ctrl+C 时漏掉已送入驱动的操作。
                pending.append(op)
                ok = fn(*args, c.byref(op))
                if ok or c.get_last_error() != 997:  # ERROR_IO_PENDING
                    pending.pop()
                    check(ok)
            while pending:
                op = pending[-1]
                status = wait(op.hEvent, 2000)
                if status == 258:  # WAIT_TIMEOUT
                    raise TimeoutError("等时传输等待超过 2 秒")
                check(status == 0)
                check(result(interface, c.byref(op), c.byref(transferred), False))
                pending.pop()
        finally:
            # 取消仅提出请求。等驱动归还所有缓冲后才可关闭事件、注销缓冲和切回 Alt 0。
            for op in pending:
                cancel(file, c.byref(op))
            for op in pending:
                result(interface, c.byref(op), c.byref(transferred), True)


## @brief 等时读的实际长度和状态在各包描述符里，不能用整笔请求的完成字节数判定。
def verify(expected, rx, packets, *, as_json=False):
    seen = set()
    highest = -1
    errors = duplicates = reordered = empty = 0
    # WinUSB 可能把一次读取拆成多个请求。各请求的 Offset 从 0 重新计算，
    # 注册缓冲区仍连续排列，每个服务周期占 SIZE 字节，包括返回空包的周期。
    base = 0
    for index, p in enumerate(packets):
        if p.Offset == 0:
            base = index * SIZE
        offset = base + p.Offset
        if (p.Status or p.Length not in (0, SIZE) or offset != index * SIZE or
                offset + p.Length > len(rx)):
            errors += 1
            continue
        if not p.Length:
            empty += 1
            continue
        data = rx[offset:offset + SIZE]
        seq = data[0]
        if seq >= COUNT or data != expected[seq]:
            errors += 1
        elif seq in seen:
            duplicates += 1
        else:
            reordered += seq < highest
            highest = max(highest, seq)
            seen.add(seq)
    missing = COUNT - len(seen)
    if as_json:
        print(json.dumps(dict(sent=COUNT, received=len(seen), missing=missing, errors=errors,
                              duplicate=duplicates, reordered=reordered, empty=empty)))
    else:
        print(f"发送 {COUNT} 包，有效回显 {len(seen)}，缺包 {missing}，错误 {errors}，"
              f"重复 {duplicates}，乱序 {reordered}，空包 {empty}")
    return not (missing or errors or duplicates or reordered)


def main():
    if sys.platform != "win32" or sys.argv[1:] not in ([], ["--json"]):
        raise SystemExit("用法：在 Windows 上运行 python echo.py [--json]")
    # 首字节为序号，其余字节每次重新生成，避免误认上次运行的残留数据。
    expected = [bytes([i]) + os.urandom(SIZE - 1) for i in range(COUNT)]
    rx = c.create_string_buffer(FRAMES * SIZE)
    packets = (Packet * FRAMES)()
    exchange(b"".join(expected), rx, packets)
    return 0 if verify(expected, rx, packets, as_json="--json" in sys.argv[1:]) else 1


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        raise SystemExit("已取消等时回显") from None
    except OSError as exc:
        raise SystemExit(f"等时回显失败，{exc}") from None
