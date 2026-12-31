/**
 * SPDX-License-Identifier: Apache-2.0
 * @file serial.c
 * @brief Windows 串口控制请求。只有 DTR 翻转会切换固件的回显会话。
 */
#include "port.h"

VOID WsDefaults(WS_PORT *p)
{
    p->baud.BaudRate = 115200;
    p->line.StopBits = 0;
    p->line.Parity = 0;
    p->line.WordLength = 8;
    p->lines = 0;
    p->mask = 0;
    p->errors = 0;
    p->aborted = FALSE;
    p->fault = STATUS_SUCCESS;
    RtlZeroMemory(&p->flow, sizeof(p->flow));
    RtlZeroMemory(&p->chars, sizeof(p->chars));
    RtlZeroMemory(&p->timeouts, sizeof(p->timeouts));
    p->chars.XonChar = 0x11;
    p->chars.XoffChar = 0x13;
}

NTSTATUS WsCoding(WS_PORT *p, ULONG baud, SERIAL_LINE_CONTROL line)
{
    if (!baud || line.StopBits > 2 || line.Parity > 4 || line.WordLength < 5 || line.WordLength > 8)
        return STATUS_INVALID_PARAMETER;
    UCHAR coding[WS_CODING_SIZE];
    RtlCopyMemory(coding, &baud, sizeof(baud));
    coding[4] = line.StopBits;
    coding[5] = line.Parity;
    coding[6] = line.WordLength;
    NTSTATUS status = p->bus.control(p->bus.header.Context, WS_CONFIG, 0, coding);
    if (NT_SUCCESS(status))
    {
        p->baud.BaudRate = baud;
        p->line = line;
    }
    return status;
}

/** @brief SetCommState 和 EscapeCommFunction 从同一份状态读写 DTR、RTS。 */
static NTSTATUS SetLines(WS_PORT *p, ULONG lines)
{
    if (lines > (WS_DTR | WS_RTS))
        return STATUS_INVALID_PARAMETER;
    if (p->lines == lines)
        return STATUS_SUCCESS;
    NTSTATUS status = ((lines ^ p->lines) & WS_DTR) ? WsSwitch(p, WS_LINES, (UCHAR)lines)
                                                    : WsCommand(p, WS_LINES, (UCHAR)lines);
    if (NT_SUCCESS(status))
    {
        p->lines = (UCHAR)lines;
        WdfWaitLockAcquire(p->data, NULL);
        p->flow.ControlHandShake = (p->flow.ControlHandShake & ~SERIAL_DTR_MASK) |
                                   ((lines & WS_DTR) ? SERIAL_DTR_CONTROL : 0);
        p->flow.FlowReplace =
            (p->flow.FlowReplace & ~SERIAL_RTS_MASK) | ((lines & WS_RTS) ? SERIAL_RTS_CONTROL : 0);
        WdfWaitLockRelease(p->data);
    }
    return status;
}

static NTSTATUS SetFlow(WS_PORT *p, const SERIAL_HANDFLOW *flow)
{
    ULONG dtr = flow->ControlHandShake & SERIAL_DTR_MASK;
    ULONG rts = flow->FlowReplace & SERIAL_RTS_MASK;
    if ((flow->ControlHandShake & SERIAL_CONTROL_INVALID) ||
        (flow->FlowReplace & SERIAL_FLOW_INVALID) || flow->XonLimit < 0 || flow->XoffLimit < 0)
        return STATUS_INVALID_PARAMETER;
    if ((dtr && dtr != SERIAL_DTR_CONTROL) || (rts && rts != SERIAL_RTS_CONTROL) ||
        (flow->ControlHandShake & (SERIAL_OUT_HANDSHAKEMASK | SERIAL_DSR_SENSITIVITY)) ||
        (flow->FlowReplace & (SERIAL_AUTO_TRANSMIT | SERIAL_AUTO_RECEIVE | SERIAL_NULL_STRIPPING |
                              SERIAL_ERROR_CHAR | SERIAL_BREAK_CHAR)))
        return STATUS_NOT_SUPPORTED;
    NTSTATUS status = SetLines(p, (dtr ? WS_DTR : 0) | (rts ? WS_RTS : 0));
    if (NT_SUCCESS(status))
    {
        WdfWaitLockAcquire(p->data, NULL);
        p->flow = *flow;
        WdfWaitLockRelease(p->data);
    }
    return status;
}

static NTSTATUS Output(WDFREQUEST request, const VOID *data, size_t size, size_t *done)
{
    PVOID out;
    NTSTATUS status = WdfRequestRetrieveOutputBuffer(request, size, &out, NULL);
    if (NT_SUCCESS(status))
    {
        RtlCopyMemory(out, data, size);
        *done = size;
    }
    return status;
}

static NTSTATUS Scalar(WDFREQUEST request, ULONG value, size_t *done)
{
    return Output(request, &value, sizeof(value), done);
}

static VOID FinishEvent(WDFREQUEST request, ULONG value)
{
    size_t done = 0;
    NTSTATUS status = Scalar(request, value, &done);
    WdfRequestCompleteWithInformation(request, status, done);
}

/** @brief 只把订阅的事件交给本路等待者。先移出队列并释放锁，再完成用户请求。 */
VOID WsSignal(WS_PORT *p, ULONG events)
{
    WDFREQUEST request = NULL;
    ULONG value = 0;
    WdfWaitLockAcquire(p->data, NULL);
    p->pending |= events & p->mask;
    if (p->pending && NT_SUCCESS(WdfIoQueueRetrieveNextRequest(p->waits, &request)))
    {
        value = p->pending;
        p->pending = 0;
    }
    WdfWaitLockRelease(p->data);
    if (value)
        FinishEvent(request, value);
}

static NTSTATUS SetMask(WS_PORT *p, ULONG mask)
{
    /* 保留标准调制解调器事件位，串口软件可与 RXCHAR 一起订阅。 */
    const ULONG valid = SERIAL_EV_RXCHAR | SERIAL_EV_RXFLAG | SERIAL_EV_TXEMPTY | SERIAL_EV_CTS |
                        SERIAL_EV_DSR | SERIAL_EV_RLSD | SERIAL_EV_BREAK | SERIAL_EV_ERR |
                        SERIAL_EV_RING | SERIAL_EV_PERR | SERIAL_EV_RX80FULL | SERIAL_EV_EVENT1 |
                        SERIAL_EV_EVENT2;
    if (mask & ~valid)
        return STATUS_INVALID_PARAMETER;
    WDFREQUEST old = NULL;
    WdfWaitLockAcquire(p->data, NULL);
    p->mask = mask;
    p->pending = 0;
    NTSTATUS status = WdfIoQueueRetrieveNextRequest(p->waits, &old);
    WdfWaitLockRelease(p->data);
    if (NT_SUCCESS(status))
        FinishEvent(old, 0);
    return STATUS_SUCCESS;
}

static NTSTATUS WaitMask(WS_PORT *p, WDFREQUEST request, size_t *done)
{
    PVOID out;
    NTSTATUS status = WdfRequestRetrieveOutputBuffer(request, sizeof(ULONG), &out, NULL);
    if (!NT_SUCCESS(status))
        return status;
    WdfWaitLockAcquire(p->data, NULL);
    ULONG waiting;
    WdfIoQueueGetState(p->waits, &waiting, NULL);
    if (!p->mask || waiting)
        status = STATUS_INVALID_PARAMETER;
    else if (p->pending)
    {
        *(ULONG *)out = p->pending;
        *done = sizeof(ULONG);
        p->pending = 0;
    }
    else
    {
        status = WdfRequestForwardToIoQueue(request, p->waits);
        if (NT_SUCCESS(status))
            status = STATUS_PENDING;
    }
    WdfWaitLockRelease(p->data);
    return status;
}

static NTSTATUS Properties(WDFREQUEST request, size_t *done)
{
    SERIAL_COMMPROP props = {0};
    props.PacketLength = sizeof(props);
    props.PacketVersion = 2;
    props.ServiceMask = SERIAL_SP_SERIALCOMM;
    props.MaxRxQueue = props.CurrentRxQueue = WS_RING;
    props.CurrentTxQueue = WS_CHUNK;
    props.MaxBaud = SERIAL_BAUD_USER;
    props.ProvSubType = SERIAL_SP_RS232;
    props.ProvCapabilities = SERIAL_PCF_TOTALTIMEOUTS | SERIAL_PCF_INTTIMEOUTS;
    props.SettableParams =
        SERIAL_SP_BAUD | SERIAL_SP_DATABITS | SERIAL_SP_STOPBITS | SERIAL_SP_PARITY;
    props.SettableBaud = SERIAL_BAUD_USER | SERIAL_BAUD_9600 | SERIAL_BAUD_115200;
    props.SettableData =
        SERIAL_DATABITS_5 | SERIAL_DATABITS_6 | SERIAL_DATABITS_7 | SERIAL_DATABITS_8;
    props.SettableStopParity = SERIAL_STOPBITS_10 | SERIAL_STOPBITS_15 | SERIAL_STOPBITS_20 |
                               SERIAL_PARITY_NONE | SERIAL_PARITY_ODD | SERIAL_PARITY_EVEN |
                               SERIAL_PARITY_MARK | SERIAL_PARITY_SPACE;
    return Output(request, &props, sizeof(props), done);
}

static NTSTATUS CommStatus(WS_PORT *p, WDFREQUEST request, size_t *done)
{
    /* 先验证输出空间，失败的查询不能确认错误或恢复收发。 */
    PVOID out;
    NTSTATUS status = WdfRequestRetrieveOutputBuffer(request, sizeof(SERIAL_STATUS), &out, NULL);
    if (!NT_SUCCESS(status))
        return status;
    status = WsCommStatus(p, out);
    if (NT_SUCCESS(status))
        *done = sizeof(SERIAL_STATUS);
    return status;
}

static size_t InputSize(ULONG code)
{
    switch (code)
    {
    case IOCTL_SERIAL_SET_BAUD_RATE:
    case IOCTL_SERIAL_SET_MODEM_CONTROL:
    case IOCTL_SERIAL_SET_WAIT_MASK:
    case IOCTL_SERIAL_PURGE:
    case IOCTL_WS_SET_BENCH:
        return sizeof(ULONG);
    case IOCTL_SERIAL_SET_QUEUE_SIZE:
        return sizeof(SERIAL_QUEUE_SIZE);
    case IOCTL_SERIAL_SET_LINE_CONTROL:
        return sizeof(SERIAL_LINE_CONTROL);
    case IOCTL_SERIAL_SET_HANDFLOW:
        return sizeof(SERIAL_HANDFLOW);
    case IOCTL_SERIAL_SET_TIMEOUTS:
        return sizeof(SERIAL_TIMEOUTS);
    case IOCTL_SERIAL_SET_CHARS:
        return sizeof(SERIAL_CHARS);
    default:
        return 0;
    }
}

/** @brief 仅处理已定义的缓冲式请求，私有接口不接受任意 USB 地址或厂商命令。 */
static NTSTATUS Dispatch(WS_PORT *p, WDFREQUEST request, ULONG code, size_t *done)
{
    union
    {
        ULONG value;
        SERIAL_LINE_CONTROL line;
        SERIAL_HANDFLOW flow;
        SERIAL_TIMEOUTS timeouts;
        SERIAL_CHARS chars;
        SERIAL_QUEUE_SIZE queue;
    } input = {0};
    size_t size = InputSize(code);
    if (size)
    {
        PVOID in;
        if (size > sizeof(input))
            return STATUS_INVALID_BUFFER_SIZE;
        NTSTATUS status = WdfRequestRetrieveInputBuffer(request, size, &in, NULL);
        if (!NT_SUCCESS(status))
            return status;
        RtlCopyMemory(&input, in, size);
    }
    ULONG value = input.value;
    switch (code)
    {
    case IOCTL_WS_GET_CHANNEL:
        return Scalar(request, p->bus.channel, done);
    case IOCTL_WS_SET_BENCH:
        if (value > 1 || !(p->lines & WS_DTR))
            return STATUS_INVALID_PARAMETER;
        return WsSwitch(p, WS_BENCH, (UCHAR)value);
    case IOCTL_SERIAL_GET_BAUD_RATE:
        return Scalar(request, p->baud.BaudRate, done);
    case IOCTL_SERIAL_SET_BAUD_RATE:
        return WsCoding(p, value, p->line);
    case IOCTL_SERIAL_GET_LINE_CONTROL:
        return Output(request, &p->line, sizeof(p->line), done);
    case IOCTL_SERIAL_SET_LINE_CONTROL:
        return WsCoding(p, p->baud.BaudRate, input.line);
    case IOCTL_SERIAL_GET_DTRRTS:
    case IOCTL_SERIAL_GET_MODEM_CONTROL:
        return Scalar(request, p->lines, done);
    case IOCTL_SERIAL_SET_MODEM_CONTROL:
        return SetLines(p, value);
    case IOCTL_SERIAL_SET_DTR:
        return SetLines(p, p->lines | WS_DTR);
    case IOCTL_SERIAL_CLR_DTR:
        return SetLines(p, p->lines & ~WS_DTR);
    case IOCTL_SERIAL_SET_RTS:
        return SetLines(p, p->lines | WS_RTS);
    case IOCTL_SERIAL_CLR_RTS:
        return SetLines(p, p->lines & ~WS_RTS);
    case IOCTL_SERIAL_GET_HANDFLOW:
        return Output(request, &p->flow, sizeof(p->flow), done);
    case IOCTL_SERIAL_SET_HANDFLOW:
        return SetFlow(p, &input.flow);
    case IOCTL_SERIAL_GET_TIMEOUTS:
        return Output(request, &p->timeouts, sizeof(p->timeouts), done);
    case IOCTL_SERIAL_SET_TIMEOUTS:
    {
        SERIAL_TIMEOUTS t = input.timeouts;
        if (t.ReadIntervalTimeout == MAXULONG && t.ReadTotalTimeoutMultiplier == MAXULONG &&
            t.ReadTotalTimeoutConstant == MAXULONG)
            return STATUS_INVALID_PARAMETER;
        WdfWaitLockAcquire(p->data, NULL);
        p->timeouts = t;
        WdfWaitLockRelease(p->data);
        return STATUS_SUCCESS;
    }
    case IOCTL_SERIAL_GET_CHARS:
        return Output(request, &p->chars, sizeof(p->chars), done);
    case IOCTL_SERIAL_SET_CHARS:
        WdfWaitLockAcquire(p->data, NULL);
        p->chars = input.chars;
        WdfWaitLockRelease(p->data);
        return STATUS_SUCCESS;
    case IOCTL_SERIAL_GET_WAIT_MASK:
        return Scalar(request, p->mask, done);
    case IOCTL_SERIAL_SET_WAIT_MASK:
        return SetMask(p, value);
    case IOCTL_SERIAL_WAIT_ON_MASK:
        return WaitMask(p, request, done);
    case IOCTL_SERIAL_GET_COMMSTATUS:
        return CommStatus(p, request, done);
    case IOCTL_SERIAL_GET_PROPERTIES:
        return Properties(request, done);
    case IOCTL_SERIAL_GET_MODEMSTATUS:
    case IOCTL_SERIAL_CONFIG_SIZE:
        return Scalar(request, 0, done);
    case IOCTL_SERIAL_PURGE:
        return WsPurge(p, value);
    case IOCTL_SERIAL_RESET_DEVICE:
        return WsSwitch(p, WS_PURGE, 0);
    case IOCTL_SERIAL_SET_QUEUE_SIZE:
        /* SetupComm 提供期望大小，驱动固定每个端口的接收预算。 */
    case IOCTL_SERIAL_SET_BREAK_OFF:
        return STATUS_SUCCESS;
    default:
        return STATUS_NOT_SUPPORTED;
    }
}

VOID WsIoctl(WDFQUEUE queue, WDFREQUEST request, size_t output, size_t input, ULONG code)
{
    WS_PORT *p = PortOf(WdfIoQueueGetDevice(queue));
    size_t done = 0;
    UNREFERENCED_PARAMETER(output);
    UNREFERENCED_PARAMETER(input);
    WdfWaitLockAcquire(p->gate, NULL);
    NTSTATUS status = p->running ? Dispatch(p, request, code, &done) : STATUS_DEVICE_NOT_READY;
    WdfWaitLockRelease(p->gate);
    if (status != STATUS_PENDING)
        WdfRequestCompleteWithInformation(request, status, done);
}
