# SPDX-License-Identifier: Apache-2.0
"""@file windows_usb.py
@brief 仅用 Windows 系统 API 打开 H417 测速固件，按提交顺序回收重叠请求。
"""
import ctypes as c
import struct
from contextlib import contextmanager, ExitStack
from time import perf_counter_ns
from uuid import UUID

D, P, B, W, U = c.c_uint32, c.c_void_p, c.c_int, c.c_wchar_p, c.c_ubyte
ref = c.byref
kernel = c.WinDLL("kernel32", use_last_error=True)
cfg = c.WinDLL("cfgmgr32", use_last_error=True)
usb = c.WinDLL("winusb", use_last_error=True)


def bind(lib, name, result, *params):
    """@brief 显式声明句柄宽度，避免在 64 位系统截断指针。"""
    fn = getattr(lib, name)
    fn.restype, fn.argtypes = result, params
    return fn


create = bind(kernel, "CreateFileW", P, W, D, D, P, D, D, P)
close = bind(kernel, "CloseHandle", B, P)
event = bind(kernel, "CreateEventW", P, P, B, B, W)
reset = bind(kernel, "ResetEvent", B, P)
wait = bind(kernel, "WaitForSingleObject", D, P, D)
cancel = bind(kernel, "CancelIoEx", B, P, P)
complete = bind(kernel, "GetOverlappedResult", B, P, P, P, B)
serial_read = bind(kernel, "ReadFile", B, P, P, D, P, P)
serial_write = bind(kernel, "WriteFile", B, P, P, D, P, P)
initialize = bind(usb, "WinUsb_Initialize", B, P, P)
free = bind(usb, "WinUsb_Free", B, P)
policy = bind(usb, "WinUsb_SetPipePolicy", B, P, U, D, D, P)
get_policy = bind(usb, "WinUsb_GetPipePolicy", B, P, U, D, P, P)
usb_read = bind(usb, "WinUsb_ReadPipe", B, P, U, P, D, P, P)
usb_write = bind(usb, "WinUsb_WritePipe", B, P, U, P, D, P, P)
usb_done = bind(usb, "WinUsb_GetOverlappedResult", B, P, P, P, B)

GUIDS = {"cdc": "86e0d1e0-8089-11d0-9ce4-08003e301f73",
         "winusb": "f7adb823-ffac-4625-a5ea-28d0368f363a"}
HUB = "f18a0e88-c30c-11d0-8815-00a0c906bed8"
TIMEOUT = 5000


def check(ok):
    if not ok:
        raise c.WinError(c.get_last_error())


def cm(code):
    if code:
        raise OSError(f"设备管理器返回 0x{code:x}")


def paths(guid, instance):
    """@brief 只枚举此实例当前在场的接口，不打开其他串口。"""
    key = c.create_string_buffer(UUID(guid).bytes_le)
    length = D()
    size = bind(cfg, "CM_Get_Device_Interface_List_SizeW", D, P, P, W, D)
    query = bind(cfg, "CM_Get_Device_Interface_ListW", D, P, W, P, D, D)
    cm(size(ref(length), key, instance, 0))
    buf = c.create_unicode_buffer(max(2, length.value))
    cm(query(key, instance, buf, len(buf), 0))
    return [path for path in buf[:].split("\0") if path]


@contextmanager
def opened(path, hub=False):
    """@brief 数据接口独占且异步，Hub 只用于同步查询连接信息。"""
    handle = create(path, 0x40000000 if hub else 0xc0000000, 3 if hub else 0,
                    None, 3, 0 if hub else 0x40000000, None)
    if handle == P(-1).value:
        raise c.WinError(c.get_last_error())
    try:
        yield handle
    finally:
        close(handle)


def require_high_speed(instance, win):
    """@brief 按目标物理端口读取 Hub 的实际速度和版本，防止误测全速或普通回显。"""
    node, parent, port = D(), D(), D()
    cm(bind(cfg, "CM_Locate_DevNodeW", D, P, W, D)(ref(node), instance, 0))
    cm(bind(cfg, "CM_Get_Parent", D, P, D, D)(ref(parent), node, 0))
    name = c.create_unicode_buffer(512)
    cm(bind(cfg, "CM_Get_Device_IDW", D, D, P, D, D)(parent, name, len(name), 0))
    prop = bind(cfg, "CM_Get_DevNode_Registry_PropertyW", D, D, D, P, P, P, D)
    cm(prop(node, 0x1d, ref(D()), ref(port), ref(D(4)), 0))
    hubs = paths(HUB, name.value)
    if len(hubs) != 1:
        raise OSError("未找到唯一的上游集线器")
    with opened(hubs[0], hub=True) as handle:
        buf = c.create_string_buffer(2048)
        struct.pack_into("<I", buf, 0, port.value)
        ioctl = bind(kernel, "DeviceIoControl", B, P, D, P, D, P, D, P, P)
        done = D()
        # IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX
        check(ioctl(handle, (0x22 << 16) | (274 << 2), buf, 4, buf, len(buf), ref(done), None))
        if (done.value < 35 or struct.unpack_from("<I", buf, 31)[0] != 1 or
                buf.raw[22:25] != b"\x01\x02\x00" or
                struct.unpack_from("<HHH", buf, 12) != (0x1a86, 0xfe0c, 0x211 if win else 0x210)):
            raise OSError("固件版本、配置或协商速度不符，请检查 P2 高速连接")


def setup_cdc(handle):
    """@brief usbser 用二进制 8N1、DTR 和 RTS，不启用软流控。波特率不限制 USB 带宽。"""
    dcb = c.create_string_buffer(28)
    struct.pack_into("<I", dcb, 0, len(dcb))
    check(bind(kernel, "GetCommState", B, P, P)(handle, dcb))
    struct.pack_into("<II", dcb, 4, 115200, 0x1011)
    struct.pack_into("BBB", dcb, 18, 8, 0, 0)
    check(bind(kernel, "SetCommState", B, P, P)(handle, dcb))
    limits = (D * 5)(0, 0, TIMEOUT, 0, TIMEOUT)
    check(bind(kernel, "SetCommTimeouts", B, P, P)(handle, limits))
    check(bind(kernel, "SetupComm", B, P, D, D)(handle, 524288, 524288))


@contextmanager
def poll_thread(cpu):
    """@brief 只在指定的 CDC 读取对照中固定当前线程，结束或出错时恢复亲和性。"""
    if cpu is None:
        yield
        return
    if not 0 <= cpu < c.sizeof(P) * 8:
        raise ValueError("逻辑处理器编号超出当前处理器组范围")
    thread = bind(kernel, "GetCurrentThread", P)()
    set_mask = bind(kernel, "SetThreadAffinityMask", c.c_size_t, P, c.c_size_t)
    previous = set_mask(thread, 1 << cpu)
    if not previous:
        raise OSError(f"无法使用逻辑处理器 {cpu}，请检查编号和进程亲和性")
    try:
        yield
    finally:
        check(set_mask(thread, previous))


def poll_event(evt, timeout_ms):
    """@brief 轮询独立完成事件，使用与阻塞等待相同的超时，返回 Win32 等待结果。"""
    deadline = perf_counter_ns() + timeout_ms * 1_000_000
    while True:
        result = wait(evt, 0)
        if result != 258 or perf_counter_ns() >= deadline:  # WAIT_TIMEOUT
            return result


class Overlapped(c.Structure):
    _fields_ = [("internal", P), ("high", P), ("offset", D), ("upper", D), ("event", P)]


class Request:
    """@brief 每笔请求保持独立事件和缓冲引用，取消后等驱动归还所有权。"""

    def __init__(self, dev, sending, *, pipe=None):
        self.dev, self.sending = dev, sending
        # 单管道测速默认用 EP1 OUT、EP2 IN。多通道示例逐笔指定管道地址。
        self.pipe = pipe if pipe is not None else (0x01 if sending else 0x82)
        self.handle = dev.usb if dev.usb else dev.file
        self.result = usb_done if dev.usb else complete
        self.evt = event(None, True, False, None)
        check(self.evt)
        self.busy = False

    def submit(self, data, offset, count):
        if self.busy or count <= 0 or offset < 0 or offset + count > len(data):
            raise ValueError("无效请求范围或槽位仍在使用")
        self.mem = (U * count).from_buffer(data, offset)
        self.ov = Overlapped(event=self.evt)
        self.actual, self.count = D(), count
        check(reset(self.evt))
        args = self.mem, count, ref(self.actual), ref(self.ov)
        if self.dev.usb:
            fn = usb_write if self.sending else usb_read
            ok = fn(self.handle, self.pipe, *args)
        else:
            ok = (serial_write if self.sending else serial_read)(self.handle, *args)
        if not ok and c.get_last_error() != 997:  # ERROR_IO_PENDING
            raise c.WinError(c.get_last_error())
        self.busy = True

    def finish(self):
        result = self.dev.wait_event(self.evt, TIMEOUT + 500)
        if result == 0xffffffff:  # WAIT_FAILED
            raise c.WinError(c.get_last_error())
        if result != 0:
            raise TimeoutError("写超时" if self.sending else "读超时")
        check(self.result(self.handle, ref(self.ov), ref(self.actual), True))
        self.busy = False
        if self.actual.value != self.count:
            raise IOError(f"短传输 {self.actual.value}/{self.count} B")

    def close(self):
        if self.busy:
            cancel(self.dev.file, ref(self.ov))
            self.result(self.handle, ref(self.ov), ref(self.actual), True)
        close(self.evt)


class Device:
    """@brief 两种后端共享控制帧、超时和排队规则。"""

    def __init__(self, file, interface, mode):
        self.file, self.usb, self.mode = file, interface, mode
        self.wait_event = wait

    def message(self, data, sending):
        req = Request(self, sending)
        try:
            req.submit(data, 0, len(data))
            req.finish()
        finally:
            req.close()

    @contextmanager
    def raw(self, enabled, chunk):
        """@brief RAW_IO 只用于已知长度的整包读。控制帧一律走普通管道。"""
        if not enabled or not self.usb:
            yield
            return
        maximum = D()
        check(get_policy(self.usb, 0x82, 8, ref(D(4)), ref(maximum)))
        if chunk > maximum.value:
            raise ValueError(f"RAW_IO 每笔最多 {maximum.value} B，请调小 --chunk-kib")
        check(policy(self.usb, 0x82, 7, 1, ref(U(1))))
        try:
            yield
        finally:
            check(policy(self.usb, 0x82, 7, 1, ref(U(0))))

    @contextmanager
    def queue(self, sending, depth):
        with ExitStack() as cleanup:
            slots = []
            for _ in range(depth):
                slot = Request(self, sending)
                cleanup.callback(slot.close)
                slots.append(slot)
            yield slots


@contextmanager
def connect(mode, poll_cpu=None):
    """@brief 用独立序列号识别测速固件，仅允许唯一匹配。"""
    if poll_cpu is not None and mode != "cdc":
        raise ValueError("固定核心轮询只用于 CDC")
    candidates = []
    for kind, guid in GUIDS.items():
        if mode not in ("auto", kind):
            continue
        serial = "H4SPEEDW01" if kind == "winusb" else "H4SPEEDC01"
        instance = "USB\\VID_1A86&PID_FE0C\\" + serial
        candidates.extend((kind, instance, path) for path in paths(guid, instance))
    if len(candidates) != 1:
        raise OSError(f"找到 {len(candidates)} 个测速接口。请核对固件、P2 数据线和 --device")
    kind, instance, path = candidates[0]
    require_high_speed(instance, kind == "winusb")
    with poll_thread(poll_cpu), opened(path) as file, ExitStack() as cleanup:
        interface = P()
        if kind == "winusb":
            check(initialize(file, ref(interface)))
            cleanup.callback(free, interface)
            for ep in (0x01, 0x82):
                check(policy(interface, ep, 3, 4, ref(D(TIMEOUT))))
        else:
            setup_cdc(file)
        dev = Device(file, interface, kind)
        if poll_cpu is not None:
            dev.wait_event = poll_event
        yield dev
