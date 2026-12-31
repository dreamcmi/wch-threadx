/**
 * SPDX-License-Identifier: Apache-2.0
 * @file stream.c
 * @brief 每个打开的串口独立执行 USB 预读、应用读取和写入。无数据时等待内核事件。
 */
#include "port.h"

static KSTART_ROUTINE Pump;
static KSTART_ROUTINE Reader;
static KSTART_ROUTINE Writer;

static VOID InitWorker(WS_WORKER *w)
{
    KeInitializeEvent(&w->stop, NotificationEvent, TRUE);
    KeInitializeEvent(&w->work, SynchronizationEvent, FALSE);
}

VOID WsInitStream(WS_PORT *p)
{
    InitWorker(&p->rx);
    InitWorker(&p->reader);
    InitWorker(&p->writer);
}

/** @brief 使用内核句柄。关停路径等线程完全退出才释放端口资源。 */
static NTSTATUS StartWorker(WS_PORT *p, WS_WORKER *w, PKSTART_ROUTINE run)
{
    OBJECT_ATTRIBUTES oa;
    InitializeObjectAttributes(&oa, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    KeClearEvent(&w->stop);
    KeSetEvent(&w->work, IO_NO_INCREMENT, FALSE);
    HANDLE handle = NULL;
    NTSTATUS status = PsCreateSystemThread(&handle, SYNCHRONIZE, &oa, NULL, NULL, run, p);
    if (NT_SUCCESS(status))
        w->thread = handle;
    return status;
}

static VOID StopWorker(WS_WORKER *w)
{
    KeSetEvent(&w->stop, IO_NO_INCREMENT, FALSE);
    if (w->thread)
    {
        ZwWaitForSingleObject(w->thread, FALSE, NULL);
        ZwClose(w->thread);
        w->thread = NULL;
    }
}

static BOOLEAN WaitWork(WS_WORKER *w, PLARGE_INTEGER timeout)
{
    PVOID events[] = {&w->stop, &w->work};
    NTSTATUS wait =
        KeWaitForMultipleObjects(2, events, WaitAny, Executive, KernelMode, FALSE, timeout, NULL);
    return wait == STATUS_WAIT_1 || wait == STATUS_TIMEOUT;
}

/** @brief 在写请求入队前计数。检查中止状态和入队使用同一把锁，避免漏掉并发提交的请求。 */
VOID WsEnqueue(WS_PORT *p, WDFREQUEST request, BOOLEAN write, size_t length)
{
    NTSTATUS status = STATUS_DEVICE_NOT_READY;
    WdfWaitLockAcquire(p->gate, NULL);
    if (p->running)
    {
        WdfWaitLockAcquire(p->data, NULL);
        if (p->aborted)
            status = p->fault;
        else
        {
            if (write)
                InterlockedAdd64(&p->txPending, (LONG64)length);
            status = WdfRequestForwardToIoQueue(request, write ? p->writes : p->reads);
            if (!NT_SUCCESS(status) && write)
                InterlockedAdd64(&p->txPending, -(LONG64)length);
        }
        WdfWaitLockRelease(p->data);
        if (NT_SUCCESS(status))
            KeSetEvent(write ? &p->writer.work : &p->reader.work, IO_NO_INCREMENT, FALSE);
    }
    WdfWaitLockRelease(p->gate);
    if (!NT_SUCCESS(status))
        WdfRequestComplete(request, status);
}

/** @brief 按原写请求的长度结算，不能用映射缓冲区的容量代替。 */
static size_t WriteLength(WDFREQUEST request)
{
    WDF_REQUEST_PARAMETERS params;
    WDF_REQUEST_PARAMETERS_INIT(&params);
    WdfRequestGetParameters(request, &params);
    return params.Parameters.Write.Length;
}

/** @brief COMSTAT 的长度字段只有 32 位。内部保留完整计数，避免 4 GiB 处回绕为零。 */
static ULONG PendingBytes(WS_PORT *p)
{
    LONG64 pending = InterlockedCompareExchange64(&p->txPending, 0, 0);
    return (ULONG)min(pending, (LONG64)MAXULONG);
}

/** @brief 框架已将取消的写从手动队列移除，工作线程不会再取到它。 */
VOID WsCancelWrite(WDFQUEUE queue, WDFREQUEST request)
{
    WS_PORT *p = PortOf(WdfIoQueueGetDevice(queue));
    InterlockedAdd64(&p->txPending, -(LONG64)WriteLength(request));
    WdfRequestComplete(request, STATUS_CANCELLED);
}

/** @brief 排队的写尚未交给 USB，按整笔撤销。已取出的请求由对应的线程结算。 */
static VOID FinishQueued(WS_PORT *p, WDFQUEUE queue, NTSTATUS status)
{
    WDFREQUEST request;
    while (NT_SUCCESS(WdfIoQueueRetrieveNextRequest(queue, &request)))
    {
        if (queue == p->writes)
            InterlockedAdd64(&p->txPending, -(LONG64)WriteLength(request));
        WdfRequestComplete(request, status);
    }
}

/**
 * @brief 记录批量传输故障。工作线程不能拿 gate 或等待自己退出。
 * 先阻止本路继续入队并唤醒在途请求，ClearCommError 再等旧线程退出并恢复收发。
 */
static VOID CommunicationError(WS_PORT *p, NTSTATUS status, BOOLEAN write)
{
    WdfWaitLockAcquire(p->data, NULL);
    if (p->aborted || KeReadStateEvent(write ? &p->writer.stop : &p->rx.stop))
    {
        WdfWaitLockRelease(p->data);
        return;
    }
    /* 虚拟串口没有 UART 的校验位或 FIFO，以帧错误表示 USB 数据传输失败。 */
    p->errors |= SERIAL_ERROR_FRAMING;
    BOOLEAN abortIo = (p->flow.ControlHandShake & SERIAL_ERROR_ABORT) != 0;
    if (!write || abortIo)
        p->fault = status;
    if (abortIo)
    {
        p->aborted = TRUE;
        KeSetEvent(&p->writer.stop, IO_NO_INCREMENT, FALSE);
        KeSetEvent(&p->rx.stop, IO_NO_INCREMENT, FALSE);
        KeSetEvent(&p->reader.stop, IO_NO_INCREMENT, FALSE);
    }
    WdfWaitLockRelease(p->data);
    if (abortIo)
    {
        FinishQueued(p, p->reads, status);
        FinishQueued(p, p->writes, status);
    }
    KeSetEvent(&p->reader.work, IO_NO_INCREMENT, FALSE);
    WsSignal(p, SERIAL_EV_ERR);
}

/** @brief 错误中止产生的停止信号应返回原始故障，普通取消仍返回取消状态。 */
static NTSTATUS CompletionStatus(WS_PORT *p, NTSTATUS status)
{
    WdfWaitLockAcquire(p->data, NULL);
    if (p->aborted)
        status = p->fault;
    WdfWaitLockRelease(p->data);
    return status;
}

static VOID ResetRx(WS_PORT *p, BOOLEAN newSession)
{
    WdfWaitLockAcquire(p->data, NULL);
    p->used = p->head = 0;
    if (newSession)
        ++p->generation;
    p->pending &= ~(SERIAL_EV_RXCHAR | SERIAL_EV_RXFLAG | SERIAL_EV_RX80FULL);
    WdfWaitLockRelease(p->data);
    KeSetEvent(&p->rx.work, IO_NO_INCREMENT, FALSE);
    KeSetEvent(&p->reader.work, IO_NO_INCREMENT, FALSE);
}

/** @brief 最迟在 10 ms 后重新检查已取出 IRP 的取消标志，数据和关停均可提前唤醒。 */
static ULONGLONG Deadline(ULONG constant, ULONG multiplier, size_t count)
{
    ULONGLONG now = KeQueryInterruptTime();
    ULONGLONG ms = constant + (ULONGLONG)multiplier * count;
    if (ms == 0 || ms > (MAXULONGLONG - now) / 10000)
        return MAXULONGLONG;
    return now + ms * 10000;
}

static SERIAL_TIMEOUTS GetTimeouts(WS_PORT *p)
{
    WdfWaitLockAcquire(p->data, NULL);
    SERIAL_TIMEOUTS timeouts = p->timeouts;
    WdfWaitLockRelease(p->data);
    return timeouts;
}

/** @brief 一次最多预读一个块。缓存不足时让端点自然反压，不能覆盖未读数据。 */
static VOID Pump(PVOID context)
{
    WS_PORT *p = context;
    while (!KeReadStateEvent(&p->rx.stop))
    {
        WdfWaitLockAcquire(p->data, NULL);
        BOOLEAN room = WS_RING - p->used >= WS_CHUNK;
        WdfWaitLockRelease(p->data);
        if (!room)
        {
            if (!WaitWork(&p->rx, NULL))
                break;
            continue;
        }
        ULONG got = 0;
        NTSTATUS status = p->bus.transfer(p->bus.header.Context, FALSE, p->in, WS_CHUNK,
                                          &p->rx.stop, NULL, MAXULONGLONG, &got);
        if (KeReadStateEvent(&p->rx.stop))
            break;
        if (!NT_SUCCESS(status))
        {
            CommunicationError(p, status, FALSE);
            break;
        }
        if (!got)
            continue;
        ULONG events = SERIAL_EV_RXCHAR;
        WdfWaitLockAcquire(p->data, NULL);
        ULONG tail = (p->head + p->used) % WS_RING;
        ULONG first = min(got, WS_RING - tail);
        RtlCopyMemory(p->ring + tail, p->in, first);
        RtlCopyMemory(p->ring, p->in + first, got - first);
        if ((p->mask & SERIAL_EV_RXFLAG) && memchr(p->in, p->chars.EventChar, got))
            events |= SERIAL_EV_RXFLAG;
        if (p->used < WS_RING * 4 / 5 && p->used + got >= WS_RING * 4 / 5)
            events |= SERIAL_EV_RX80FULL;
        p->used += got;
        WdfWaitLockRelease(p->data);
        KeSetEvent(&p->reader.work, IO_NO_INCREMENT, FALSE);
        WsSignal(p, events);
    }
    PsTerminateSystemThread(STATUS_SUCCESS);
}

/** @brief 支持立即返回、等首字节、总超时和字节间隔超时，超时时保留已读长度。 */
static NTSTATUS ReadBytes(WS_PORT *p, WDFREQUEST request, PUCHAR out, size_t size, size_t *done)
{
    SERIAL_TIMEOUTS t = GetTimeouts(p);
    BOOLEAN special = t.ReadIntervalTimeout == MAXULONG;
    BOOLEAN immediate = special && !t.ReadTotalTimeoutConstant && !t.ReadTotalTimeoutMultiplier;
    BOOLEAN firstByte = special && t.ReadTotalTimeoutMultiplier == MAXULONG;
    ULONGLONG end =
        Deadline(t.ReadTotalTimeoutConstant, firstByte ? 0 : t.ReadTotalTimeoutMultiplier, size);
    ULONGLONG intervalEnd = MAXULONGLONG;
    ULONG generation = 0;
    for (;;)
    {
        if (KeReadStateEvent(&p->reader.stop) || WdfRequestIsCanceled(request))
            return STATUS_CANCELLED;
        WdfWaitLockAcquire(p->data, NULL);
        if (p->aborted)
        {
            WdfWaitLockRelease(p->data);
            return STATUS_CANCELLED;
        }
        /* DTR 翻转时，已有数据的读立即返回，空读继续等，避免拼接两次会话。 */
        if (*done && generation != p->generation)
        {
            WdfWaitLockRelease(p->data);
            return STATUS_SUCCESS;
        }
        generation = p->generation;
        ULONG copied = (ULONG)min(size - *done, p->used);
        ULONG first = min(copied, WS_RING - p->head);
        RtlCopyMemory(out + *done, p->ring + p->head, first);
        RtlCopyMemory(out + *done + first, p->ring, copied - first);
        p->head = (p->head + copied) % WS_RING;
        p->used -= copied;
        NTSTATUS fault = p->fault;
        WdfWaitLockRelease(p->data);
        if (copied)
        {
            *done += copied;
            KeSetEvent(&p->rx.work, IO_NO_INCREMENT, FALSE);
            if (!special && t.ReadIntervalTimeout)
                intervalEnd = Deadline(t.ReadIntervalTimeout, 0, 0);
        }
        if (*done == size || (firstByte && *done))
            return STATUS_SUCCESS;
        if (!NT_SUCCESS(fault))
            return *done ? STATUS_SUCCESS : fault;
        ULONGLONG now = KeQueryInterruptTime();
        ULONGLONG stop = min(end, intervalEnd);
        if (immediate || now >= stop)
            return STATUS_SUCCESS;
        LARGE_INTEGER delay;
        delay.QuadPart = -(LONGLONG)min(stop - now, 100000ull);
        if (!WaitWork(&p->reader, &delay))
            return STATUS_CANCELLED;
    }
}

static VOID Reader(PVOID context)
{
    WS_PORT *p = context;
    while (WaitWork(&p->reader, NULL))
    {
        WDFREQUEST request;
        while (!KeReadStateEvent(&p->reader.stop) &&
               NT_SUCCESS(WdfIoQueueRetrieveNextRequest(p->reads, &request)))
        {
            PVOID buffer;
            size_t size, done = 0;
            NTSTATUS status = WdfRequestRetrieveOutputBuffer(request, 1, &buffer, &size);
            if (NT_SUCCESS(status))
                status = ReadBytes(p, request, buffer, size, &done);
            status = CompletionStatus(p, status);
            WdfRequestCompleteWithInformation(request, status, NT_SUCCESS(status) ? done : 0);
        }
    }
    PsTerminateSystemThread(STATUS_SUCCESS);
}

/** @brief 一笔应用写可以跨多个块。取消或短写后不重发，以免重复交付。 */
static NTSTATUS WriteBytes(WS_PORT *p, WDFREQUEST request, PUCHAR input, size_t size, size_t *done)
{
    SERIAL_TIMEOUTS t = GetTimeouts(p);
    ULONGLONG end = Deadline(t.WriteTotalTimeoutConstant, t.WriteTotalTimeoutMultiplier, size);
    while (*done < size)
    {
        if (KeReadStateEvent(&p->writer.stop) || WdfRequestIsCanceled(request))
            return STATUS_CANCELLED;
        if (KeQueryInterruptTime() >= end)
            return STATUS_IO_TIMEOUT;
        ULONG part = (ULONG)min(size - *done, WS_CHUNK);
        ULONG actual = 0;
        RtlCopyMemory(p->out, input + *done, part);
        NTSTATUS status =
            p->bus.transfer(p->bus.header.Context, TRUE, p->out, part, &p->writer.stop,
                            WdfRequestWdmGetIrp(request), end, &actual);
        if (NT_SUCCESS(status))
        {
            *done += actual;
            InterlockedAdd64(&p->txPending, -(LONG64)actual);
            if (actual != part)
                status = STATUS_DEVICE_DATA_ERROR;
        }
        if (!NT_SUCCESS(status))
        {
            if (WdfRequestIsCanceled(request))
                return STATUS_CANCELLED;
            if (status != STATUS_IO_TIMEOUT && status != STATUS_CANCELLED)
                CommunicationError(p, status, TRUE);
            return status;
        }
    }
    return STATUS_SUCCESS;
}

static VOID Writer(PVOID context)
{
    WS_PORT *p = context;
    while (WaitWork(&p->writer, NULL))
    {
        WDFREQUEST request;
        while (!KeReadStateEvent(&p->writer.stop) &&
               NT_SUCCESS(WdfIoQueueRetrieveNextRequest(p->writes, &request)))
        {
            PVOID buffer;
            size_t size = WriteLength(request), done = 0;
            NTSTATUS status = WdfRequestRetrieveInputBuffer(request, size, &buffer, NULL);
            if (NT_SUCCESS(status))
                status = WriteBytes(p, request, buffer, size, &done);
            if (done < size)
                InterlockedAdd64(&p->txPending, -(LONG64)(size - done));
            status = CompletionStatus(p, status);
            WdfRequestCompleteWithInformation(request, status, done);
            if (NT_SUCCESS(status) && !PendingBytes(p))
                WsSignal(p, SERIAL_EV_TXEMPTY);
        }
    }
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static NTSTATUS StartMissing(WS_PORT *p)
{
    NTSTATUS status = STATUS_SUCCESS;
    /* 创建线程会清除停止事件，不能盖掉并发传输刚报告的错误中止。 */
    WdfWaitLockAcquire(p->data, NULL);
    if (p->aborted)
    {
        WdfWaitLockRelease(p->data);
        return STATUS_SUCCESS;
    }
    if (!p->rx.thread)
        status = StartWorker(p, &p->rx, Pump);
    if (NT_SUCCESS(status) && !p->reader.thread)
        status = StartWorker(p, &p->reader, Reader);
    if (NT_SUCCESS(status) && !p->writer.thread)
        status = StartWorker(p, &p->writer, Writer);
    WdfWaitLockRelease(p->data);
    if (!NT_SUCCESS(status))
        WsStop(p, TRUE);
    return status;
}

/**
 * @brief 由 IOCTL_SERIAL_GET_COMMSTATUS 确认本路错误。调用方持有 gate。
 * 等旧线程和 USB 请求退出后再清除错误，期间释放 data，让工作线程可以完成请求。
 */
NTSTATUS WsCommStatus(WS_PORT *p, PSERIAL_STATUS state)
{
    WdfWaitLockAcquire(p->data, NULL);
    BOOLEAN recover = !NT_SUCCESS(p->fault);
    if (recover)
    {
        WdfWaitLockRelease(p->data);
        StopWorker(&p->rx);
        WdfWaitLockAcquire(p->data, NULL);
        if (p->aborted)
        {
            WdfWaitLockRelease(p->data);
            StopWorker(&p->writer);
            StopWorker(&p->reader);
            WdfWaitLockAcquire(p->data, NULL);
            p->aborted = FALSE;
        }
        p->fault = STATUS_SUCCESS;
    }
    RtlZeroMemory(state, sizeof(*state));
    state->Errors = p->errors;
    p->errors = 0;
    state->AmountInInQueue = p->used;
    state->AmountInOutQueue = PendingBytes(p);
    WdfWaitLockRelease(p->data);
    return recover ? StartMissing(p) : STATUS_SUCCESS;
}

NTSTATUS WsStart(WS_PORT *p)
{
    NTSTATUS status = WsCommand(p, WS_OPEN, 0);
    if (!NT_SUCCESS(status))
        return status;
    p->running = TRUE;
    p->bench = FALSE;
    if (!p->aborted)
        p->fault = STATUS_SUCCESS;
    p->pending = 0;
    ResetRx(p, TRUE);
    status = WsCoding(p, p->baud.BaudRate, p->line);
    if (NT_SUCCESS(status))
        status = WsCommand(p, WS_LINES, p->lines);
    if (!NT_SUCCESS(status))
    {
        WsStop(p, TRUE);
        return status;
    }
    return StartMissing(p);
}

VOID WsStop(WS_PORT *p, BOOLEAN notifyDevice)
{
    if (!p->running)
        return;
    p->running = FALSE;
    StopWorker(&p->writer);
    StopWorker(&p->rx);
    StopWorker(&p->reader);
    FinishQueued(p, p->reads, STATUS_CANCELLED);
    FinishQueued(p, p->writes, STATUS_CANCELLED);
    FinishQueued(p, p->waits, STATUS_CANCELLED);
    if (notifyDevice)
        (void)WsCommand(p, WS_CLOSE, 0);
    ResetRx(p, TRUE);
}

/** @brief 只切换本通道。先等在途 USB 请求结束，再清旧会话和发送 EP0 命令。 */
static NTSTATUS RestartSession(WS_PORT *p, UCHAR command, UCHAR arg, BOOLEAN cancelReads)
{
    StopWorker(&p->writer);
    StopWorker(&p->rx);
    FinishQueued(p, p->writes, STATUS_CANCELLED);
    if (cancelReads)
    {
        StopWorker(&p->reader);
        FinishQueued(p, p->reads, STATUS_CANCELLED);
    }
    WdfWaitLockAcquire(p->data, NULL);
    if (!p->aborted)
        p->fault = STATUS_SUCCESS;
    WdfWaitLockRelease(p->data);
    ResetRx(p, command != WS_PURGE);
    p->bench = command == WS_BENCH && arg;
    NTSTATUS status = WsCommand(p, command, arg);
    if (!NT_SUCCESS(status))
    {
        WsStop(p, TRUE);
        return status;
    }
    return StartMissing(p);
}

NTSTATUS WsSwitch(WS_PORT *p, UCHAR command, UCHAR arg)
{
    return RestartSession(p, command, arg, command != WS_LINES);
}

/** @brief CLEAR 只清缓存，ABORT 才取消对应的应用请求。调用方持有 gate，期间不会新增写。 */
NTSTATUS WsPurge(WS_PORT *p, ULONG flags)
{
    const ULONG both = SERIAL_PURGE_RXCLEAR | SERIAL_PURGE_TXCLEAR;
    if (!flags || (flags & ~(both | SERIAL_PURGE_TXABORT | SERIAL_PURGE_RXABORT)))
        return STATUS_INVALID_PARAMETER;
    if ((flags & both) == both)
    {
        /* 固件的 PURGE 会同时撤销两个方向。若仍有应用写，不能替应用选择 TXABORT。 */
        ULONG queued, active;
        WdfIoQueueGetState(p->writes, &queued, &active);
        if (!(flags & SERIAL_PURGE_TXABORT) && (queued || active))
            return STATUS_INVALID_DEVICE_STATE;
        return RestartSession(p, WS_PURGE, 0, (flags & SERIAL_PURGE_RXABORT) != 0);
    }
    /* 不另设发送缓存。每块数据提交到 USB 后才累计该写请求的完成长度。 */
    if (flags & SERIAL_PURGE_TXABORT)
    {
        StopWorker(&p->writer);
        FinishQueued(p, p->writes, STATUS_CANCELLED);
    }
    if (flags & SERIAL_PURGE_RXABORT)
    {
        StopWorker(&p->reader);
        FinishQueued(p, p->reads, STATUS_CANCELLED);
    }
    if (flags & SERIAL_PURGE_RXCLEAR)
        ResetRx(p, FALSE);
    return StartMissing(p);
}
