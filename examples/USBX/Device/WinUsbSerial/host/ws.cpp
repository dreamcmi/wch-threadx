/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ws.cpp
 * @brief Windows x64 WinUSB 类串口 DLL。只打开对应序列号和管道布局的设备。
 */
#define WS_BUILD
#include "ws.h"
#include "ws_protocol.h"
#include <windows.h>
#include <cfgmgr32.h>
#include <winusb.h>
#include <cstddef>
#include <new>

struct ws_rx
{
    OVERLAPPED ov{};
    bool pending = false;
    ULONG begin = 0, end = 0;
    UCHAR data[65536];
};

struct ws_channel
{
    bool opened = false;
    uint8_t lines = 0;
    ws_rx rx;
};

struct ws_device
{
    HANDLE file = INVALID_HANDLE_VALUE;
    WINUSB_INTERFACE_HANDLE usb = nullptr;
    SRWLOCK ep0 = SRWLOCK_INIT;
    // 通道号和端点号一致，下标 0 留给控制端点。
    ws_channel channels[WS_PORTS + 1];
};
static_assert(sizeof(ws_status) == WS_STATUS_SIZE);
static_assert(offsetof(ws_status, baud) == 4 && offsetof(ws_status, version) == 11);
static_assert(offsetof(ws_status, rx) == 12 && offsetof(ws_status, generation) == 20);

/** @brief 先检查下标再访问通道。未打开时不向驱动提交等待中的读写。 */
static DWORD check_channel(const ws_device *d, uint8_t n, bool require_open = true)
{
    if (!d || n < 1 || n > WS_PORTS)
        return ERROR_INVALID_PARAMETER;
    return require_open && !d->channels[n].opened ? ERROR_NOT_READY : ERROR_SUCCESS;
}

/** @brief 锁只串行化 EP0，各路数据管道互不等待。 */
static DWORD control(ws_device *d, uint8_t n, uint8_t cmd, uint8_t arg, void *buf, USHORT size)
{
    WINUSB_SETUP_PACKET setup{};
    setup.RequestType = static_cast<UCHAR>(cmd == WS_STATUS ? WS_REQUEST_IN : WS_REQUEST_OUT);
    setup.Request = cmd;
    setup.Value = static_cast<USHORT>((n << 8) | arg);
    setup.Length = size;
    ULONG done = 0;
    AcquireSRWLockExclusive(&d->ep0);
    DWORD err =
        WinUsb_ControlTransfer(d->usb, setup, static_cast<PUCHAR>(buf), size, &done, nullptr)
            ? ERROR_SUCCESS
            : GetLastError();
    ReleaseSRWLockExclusive(&d->ep0);
    return err ? err : done == size ? ERROR_SUCCESS : ERROR_INVALID_DATA;
}

static void cancel_read(ws_device *d, uint8_t n);

void ws_disconnect(ws_device *d)
{
    if (!d)
        return;
    if (d->usb)
    {
        for (uint8_t i = 1; i <= WS_PORTS; ++i)
        {
            auto &ch = d->channels[i];
            cancel_read(d, i);
            if (ch.opened)
                (void)control(d, i, WS_CLOSE, 0, nullptr, 0);
            if (ch.rx.ov.hEvent)
                CloseHandle(ch.rx.ov.hEvent);
        }
        WinUsb_Free(d->usb);
    }
    if (d->file != INVALID_HANDLE_VALUE)
        CloseHandle(d->file);
    delete d;
}

uint32_t ws_query(ws_device *d, uint8_t n, ws_status *out)
{
    if (!out || check_channel(d, n, false))
        return ERROR_INVALID_PARAMETER;
    DWORD e = control(d, n, WS_STATUS, 0, out, sizeof(*out));
    return e ? e : (out->channel == n && out->version == WS_VERSION ? 0 : ERROR_INVALID_DATA);
}

/** @brief 核对接口 0 的批量类型、方向、端点号、协议版本，拒绝其他回显示例。 */
static DWORD probe(ws_device *d)
{
    USB_INTERFACE_DESCRIPTOR itf{};
    if (!WinUsb_QueryInterfaceSettings(d->usb, 0, &itf))
        return GetLastError();
    constexpr unsigned endpoints = 2 * WS_PORTS;
    if (itf.bInterfaceNumber || itf.bInterfaceClass != 255 || itf.bNumEndpoints != endpoints)
        return ERROR_INVALID_DATA;
    unsigned mask = 0;
    for (UCHAR i = 0; i < endpoints; ++i)
    {
        WINUSB_PIPE_INFORMATION pipe{};
        if (!WinUsb_QueryPipe(d->usb, 0, i, &pipe))
            return GetLastError();
        unsigned n = pipe.PipeId & 0x7f;
        if (!n || n > WS_PORTS || pipe.PipeType != UsbdPipeTypeBulk ||
            (pipe.MaximumPacketSize != WS_PACKET && pipe.MaximumPacketSize != 64))
            return ERROR_INVALID_DATA;
        mask |= 1u << ((n - 1) + ((pipe.PipeId & 0x80) ? WS_PORTS : 0));
    }
    ws_status state{};
    return mask == (1u << endpoints) - 1 ? ws_query(d, 1, &state) : ERROR_INVALID_DATA;
}

uint32_t ws_connect(ws_device **result)
{
    if (!result)
        return ERROR_INVALID_PARAMETER;
    *result = nullptr;
    GUID device_guid = {
        0xf7adb823, 0xffac, 0x4625, {0xa5, 0xea, 0x28, 0xd0, 0x36, 0x8f, 0x36, 0x3a}};
    WCHAR instance[] = L"USB\\VID_1A86&PID_FE65\\WCHSER0701";
    WCHAR paths[2048]{};
    CONFIGRET rc = CM_Get_Device_Interface_ListW(&device_guid, instance, paths, ARRAYSIZE(paths),
                                                 CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
    if (rc != CR_SUCCESS || !paths[0] || paths[wcslen(paths) + 1])
        return ERROR_DEVICE_NOT_CONNECTED;
    ws_device *d = new (std::nothrow) ws_device;
    if (!d)
        return ERROR_OUTOFMEMORY;
    d->file = CreateFileW(paths, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                          FILE_FLAG_OVERLAPPED, nullptr);
    DWORD e = 0;
    if (d->file == INVALID_HANDLE_VALUE || !WinUsb_Initialize(d->file, &d->usb))
        e = GetLastError();
    else
        e = probe(d);
    if (e)
        ws_disconnect(d);
    else
        *result = d;
    return e;
}

/** @brief 回收指定通道正在等待的读请求，退出前确保驱动已归还缓冲区。 */
static void cancel_read(ws_device *d, uint8_t n)
{
    auto &rx = d->channels[n].rx;
    if (rx.pending)
    {
        ULONG done = 0;
        CancelIoEx(d->file, &rx.ov);
        WinUsb_GetOverlappedResult(d->usb, &rx.ov, &done, TRUE);
        rx.pending = false;
    }
    rx.begin = rx.end = 0;
}

/** @brief 调用方已检查通道。切换失败时禁止继续收发，须重新打开以同步主机和设备。 */
static DWORD transition(ws_device *d, uint8_t n, uint8_t cmd, uint8_t arg)
{
    cancel_read(d, n);
    DWORD err = control(d, n, cmd, arg, nullptr, 0);
    if (!err && !WinUsb_FlushPipe(d->usb, static_cast<UCHAR>(0x80 | n)))
        err = GetLastError();
    if (err)
        d->channels[n].opened = false;
    return err;
}

uint32_t ws_open(ws_device *d, uint8_t n, int enable)
{
    if (check_channel(d, n, false))
        return ERROR_INVALID_PARAMETER;
    DWORD err = transition(d, n, static_cast<uint8_t>(enable ? WS_OPEN : WS_CLOSE), 0);
    if (!err)
    {
        d->channels[n].opened = enable != 0;
        d->channels[n].lines = 0;
    }
    return err;
}

uint32_t ws_lines(ws_device *d, uint8_t n, uint8_t lines)
{
    if (lines > (WS_DTR | WS_RTS))
        return ERROR_INVALID_PARAMETER;
    DWORD err = check_channel(d, n);
    if (err)
        return err;
    auto &ch = d->channels[n];
    err = ((lines ^ ch.lines) & WS_DTR) ? transition(d, n, WS_LINES, lines)
                                        : control(d, n, WS_LINES, lines, nullptr, 0);
    if (!err)
        ch.lines = lines;
    return err;
}

uint32_t ws_config(ws_device *d, uint8_t n, uint32_t baud, uint8_t stop, uint8_t parity,
                   uint8_t bits)
{
    if (!baud || stop > 2 || parity > 4 || bits < 5 || bits > 8)
        return ERROR_INVALID_PARAMETER;
    DWORD err = check_channel(d, n);
    if (err)
        return err;
    uint8_t coding[WS_CODING_SIZE] = {0, 0, 0, 0, stop, parity, bits};
    memcpy(coding, &baud, sizeof(baud));
    return control(d, n, WS_CONFIG, 0, coding, sizeof(coding));
}

uint32_t ws_purge(ws_device *d, uint8_t n)
{
    DWORD err = check_channel(d, n);
    return err ? err : transition(d, n, WS_PURGE, 0);
}

/** @brief 在 DLL 内持有在途读请求。用户等待超时不撤销 DMA，也不丢弃已收到的整包。 */
uint32_t ws_read(ws_device *d, uint8_t n, void *data, uint32_t capacity, uint32_t timeout,
                 uint32_t *actual)
{
    if (!actual || !data || !capacity)
        return ERROR_INVALID_PARAMETER;
    *actual = 0;
    DWORD err = check_channel(d, n);
    if (err)
        return err;
    auto &rx = d->channels[n].rx;
    ULONGLONG start = GetTickCount64();
    while (rx.begin == rx.end)
    {
        if (!rx.pending)
        {
            HANDLE event = rx.ov.hEvent;
            if (!event)
                event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            if (!event)
                return GetLastError();
            rx.ov = {};
            rx.ov.hEvent = event;
            ResetEvent(event);
            ULONG count = 0;
            if (!WinUsb_ReadPipe(d->usb, static_cast<UCHAR>(n | 0x80), rx.data, sizeof(rx.data),
                                 &count, &rx.ov))
            {
                err = GetLastError();
                if (err != ERROR_IO_PENDING)
                    return err;
            }
            rx.pending = true;
        }
        ULONGLONG elapsed = GetTickCount64() - start;
        DWORD remaining = timeout == INFINITE  ? INFINITE
                          : elapsed >= timeout ? 0
                                               : timeout - static_cast<DWORD>(elapsed);
        DWORD result = WaitForSingleObject(rx.ov.hEvent, remaining);
        if (result == WAIT_TIMEOUT)
            return 0;
        if (result != WAIT_OBJECT_0)
            return GetLastError();
        rx.pending = false;
        rx.begin = rx.end = 0;
        ULONG received = 0;
        if (!WinUsb_GetOverlappedResult(d->usb, &rx.ov, &received, TRUE))
            return GetLastError();
        rx.end = received;
    }
    ULONG count = min(rx.end - rx.begin, capacity);
    memcpy(data, rx.data + rx.begin, count);
    rx.begin += count;
    *actual = count;
    return 0;
}

uint32_t ws_write(ws_device *d, uint8_t n, const void *data, uint32_t length, uint32_t timeout,
                  uint32_t *actual)
{
    if (!data || !length || !actual)
        return ERROR_INVALID_PARAMETER;
    *actual = 0;
    DWORD err = check_channel(d, n);
    if (err)
        return err;
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ov.hEvent)
        return GetLastError();
    ULONG sent = 0;
    if (!WinUsb_WritePipe(d->usb, n, static_cast<PUCHAR>(const_cast<void *>(data)), length, &sent,
                          &ov))
        err = GetLastError();
    if (!err || err == ERROR_IO_PENDING)
    {
        DWORD wait = err ? WaitForSingleObject(ov.hEvent, timeout) : WAIT_OBJECT_0;
        DWORD wait_error = wait == WAIT_FAILED ? GetLastError() : ERROR_TIMEOUT;
        if (wait != WAIT_OBJECT_0)
            CancelIoEx(d->file, &ov);
        // 即使取消请求也要等驱动释放调用方的缓冲区和栈上的 OVERLAPPED。
        if (!WinUsb_GetOverlappedResult(d->usb, &ov, &sent, TRUE))
            err = wait == WAIT_OBJECT_0 ? GetLastError() : wait_error;
        else
            err = ERROR_SUCCESS;
    }
    if (!err)
    {
        *actual = sent;
        if (sent != length)
            err = ERROR_WRITE_FAULT;
    }
    CloseHandle(ov.hEvent);
    return err;
}
