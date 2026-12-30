# SPDX-License-Identifier: Apache-2.0
"""@file winusb_serial.py
@brief 共用一个 WinUSB 句柄的七路字节流。Python 3.10+，Windows x64。
"""
import ctypes as c
import struct
import sys
from contextlib import suppress
from pathlib import Path
from threading import TIMEOUT_MAX, Condition, Lock, RLock, Thread
from time import monotonic

CHANNELS = range(1, 8)
_STATUS = struct.Struct("<BBBBIBBBBIII")
_FIELDS = ("channel", "lines", "opened", "benchmark", "baud", "stop", "parity", "bits",
           "version", "rx", "tx", "generation")
_DTR, _RTS = 1, 2


def _load():
    """@brief 先查找随程序分发的 DLL，再查找仓库构建产物。"""
    base = Path(__file__).resolve().parent
    path = base / "WinUsbSerial.dll"
    if not path.exists() and not getattr(sys, "frozen", False) and len(base.parents) >= 5:
        path = base.parents[4] / "build/examples/dual-usbx-winusb-serial/host" / path.name
    lib = c.CDLL(str(path))
    p, u, b = c.c_void_p, c.c_uint32, c.c_uint8
    for name, args in {
        "connect": [p], "disconnect": [p], "open": [p, b, c.c_int],
        "config": [p, b, u, b, b, b], "lines": [p, b, b], "query": [p, b, p],
        "purge": [p, b], "read": [p, b, p, u, u, p], "write": [p, b, p, u, u, p],
    }.items():
        fn = getattr(lib, "ws_" + name)
        fn.argtypes = args
        fn.restype = None if name == "disconnect" else u
    return lib


_dll = _load()
_lock = Lock()
_device = c.c_void_p()
_ports = set()


def _check(code):
    if code:
        raise c.WinError(code)


def _check_coding(baudrate, bits, parity, stop):
    if type(baudrate) is not int or not 1 <= baudrate <= 0xffffffff:
        raise ValueError("波特率必须为 1～4294967295 的整数")
    if not (type(bits) is int and 5 <= bits <= 8 and type(parity) is int and 0 <= parity <= 4
            and type(stop) is int and 0 <= stop <= 2):
        raise ValueError("数据位、校验或停止位超出范围")


class Serial:
    """@brief 通道 1～7。默认打开后 DTR 低，读超时返回已收部分，写超时抛出异常。"""

    def __init__(self, channel, timeout=1.0, baudrate=115200, dtr=False, rts=False,
                 *, bits=8, parity=0, stop=0):
        if type(channel) is not int or channel not in CHANNELS:
            raise ValueError("通道号必须为 1～7")
        _check_coding(baudrate, bits, parity, stop)
        self._channel, self.timeout = channel, timeout
        self._reader = self._error = None
        # 本路锁顺序为写入、控制及在途读、接收缓存。阻塞读等待期间只释放和重获缓存锁。
        self._write, self._control = RLock(), Lock()
        self._cv = Condition()
        self._data = bytearray()
        self._limit = 1024 * 1024
        self._lines = 0
        self._epoch = 0
        self._closed = False
        with _lock:
            if channel in _ports:
                raise OSError(f"通道 {channel} 已打开")
            if not _ports:
                _check(_dll.ws_connect(c.byref(_device)))
            _ports.add(channel)
        try:
            _check(_dll.ws_open(_device, channel, 1))
            self.configure(baudrate, bits, parity, stop)
            self.set_lines(dtr, rts)
            self._reader = Thread(target=self._receive, daemon=True, name=f"RX{channel}")
            self._reader.start()
        except BaseException:
            # 拔线时关闭也可能失败，保留最初的打开错误。
            with suppress(OSError):
                self.close()
            raise

    @property
    def channel(self):
        """@brief 打开时绑定的通道号，直到关闭都不可更改。"""
        return self._channel

    @property
    def timeout(self):
        return self._timeout

    @timeout.setter
    def timeout(self, value):
        if value is not None and (type(value) not in (int, float) or not 0 <= value <= TIMEOUT_MAX):
            raise ValueError("读超时须为系统支持的非负秒数或 None")
        self._timeout = value

    def _ensure(self):
        if self._closed:
            raise OSError("通道已关闭")
        if self._error:
            raise self._error

    def _receive(self):
        """@brief 缓存满后暂停挂读，等应用腾出空间。切换 DTR 时清除旧会话的数据。"""
        buf, got = c.create_string_buffer(65536), c.c_uint32()
        try:
            while True:
                with self._cv:
                    self._cv.wait_for(lambda: self._closed or len(self._data) < self._limit)
                    if self._closed:
                        return
                    limit = min(len(buf), self._limit - len(self._data))
                    epoch = self._epoch
                with self._control:
                    if self._closed:
                        return
                    if epoch != self._epoch:
                        continue
                    _check(_dll.ws_read(_device, self.channel, buf, limit, 12, c.byref(got)))
                    if got.value:
                        with self._cv:
                            self._data.extend(buf[:got.value])
                            self._cv.notify_all()
                # 控制请求和关闭不能一直等在正在轮询的读线程之后。
                if not got.value:
                    with self._cv:
                        self._cv.wait(0.001)
        except OSError as error:
            with self._cv:
                self._error = error
                self._cv.notify_all()

    def configure(self, baudrate=115200, bits=8, parity=0, stop=0):
        """@brief 配置串口参数。stop 为 0/1/2，分别对应 1/1.5/2 位。"""
        _check_coding(baudrate, bits, parity, stop)
        with self._control:
            self._ensure()
            _check(_dll.ws_config(_device, self.channel, baudrate, stop, parity, bits))

    def status(self):
        """@brief 从设备回读本路实际状态、参数和计数。"""
        buf = c.create_string_buffer(_STATUS.size)
        with self._control:
            self._ensure()
            _check(_dll.ws_query(_device, self.channel, buf))
        return dict(zip(_FIELDS, _STATUS.unpack(buf.raw), strict=True))

    def _discard(self):
        with self._cv:
            self._epoch += 1
            self._data.clear()
            self._cv.notify_all()

    def set_lines(self, dtr, rts):
        """@brief 原子更新两条控制线。仅 DTR 跳变会清空旧会话。"""
        lines = (_DTR if dtr else 0) | (_RTS if rts else 0)
        with self._write, self._control:
            self._ensure()
            _check(_dll.ws_lines(_device, self.channel, lines))
            if (lines ^ self._lines) & _DTR:
                self._discard()
            self._lines = lines

    @property
    def dtr(self):
        return bool(self._lines & _DTR)

    @dtr.setter
    def dtr(self, value):
        # 读取另一条线和写回必须在同一把锁内，否则并发赋值会覆盖对方。
        with self._write:
            self.set_lines(value, self.rts)

    @property
    def rts(self):
        return bool(self._lines & _RTS)

    @rts.setter
    def rts(self, value):
        with self._write:
            self.set_lines(self.dtr, value)

    @property
    def in_waiting(self):
        with self._cv:
            self._ensure()
            return len(self._data)

    def purge(self):
        """@brief 同时丢弃设备和主机端本路缓存，不改变 DTR。"""
        with self._write, self._control:
            self._ensure()
            _check(_dll.ws_purge(_device, self.channel))
            self._discard()

    def write(self, data, timeout=5.0):
        """@brief 二进制写入。超时可能已部分交付，调用方不可盲目重发。"""
        if isinstance(data, int):
            raise TypeError("请传入字节数据，单个字节可用 bytes([value])")
        data = bytes(data)
        if (len(data) > 0xffffffff or type(timeout) not in (int, float)
                or not 0 <= timeout <= 4294967):
            raise ValueError("长度或写超时超出范围")
        with self._write:
            self._ensure()
            if not data:
                return 0
            sent = c.c_uint32()
            _check(_dll.ws_write(_device, self.channel, data, len(data),
                                 int(timeout * 1000), c.byref(sent)))
            return sent.value

    def read(self, size=1):
        """@brief 读取指定长度，超时或会话切换时结束。timeout=0 立即返回。"""
        if type(size) is not int or size < 0:
            raise ValueError("读取长度必须为非负整数")
        timeout = self.timeout
        end = None if timeout is None else monotonic() + timeout
        result = bytearray()
        with self._cv:
            self._ensure()
            epoch = self._epoch
            while len(result) < size:
                self._ensure()
                if epoch != self._epoch:
                    raise OSError("读取期间本路会话已切换")
                n = min(len(self._data), size - len(result))
                if n:
                    result.extend(self._data[:n])
                    del self._data[:n]
                    self._cv.notify_all()
                    continue
                wait = None if end is None else end - monotonic()
                if wait is not None and wait <= 0:
                    break
                self._cv.wait(wait)
        return bytes(result)

    def close(self):
        """@brief 唤醒读者，等待本路后台线程退出。最后一路关闭后释放设备。"""
        with self._write:
            if self._closed:
                return
            with self._cv:
                self._closed = True
                self._cv.notify_all()
            if self._reader and self._reader.is_alive():
                self._reader.join()
            with self._control:
                try:
                    code = _dll.ws_open(_device, self.channel, 0)
                    if not self._error:
                        _check(code)
                finally:
                    with _lock:
                        _ports.remove(self.channel)
                        if not _ports:
                            _dll.ws_disconnect(_device)
                            _device.value = None

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        if exc[0] is None:
            self.close()
        else:
            with suppress(OSError):
                self.close()
