/**
 * SPDX-License-Identifier: Apache-2.0
 * @file port.h
 * @brief 单个串口的 PnP、串口设置、请求队列和接收缓存。
 */
#pragma once
#include "transport.h"
#include <ntddser.h>
#include "wscom.h"

#define WS_RING (4u * WS_CHUNK)
typedef struct
{
    HANDLE thread;
    KEVENT stop;
    KEVENT work;
} WS_WORKER;

typedef struct
{
    WS_TRANSPORT bus;
    WCHAR deviceName[128];
    WCHAR portName[24];
    BOOLEAN mapped, powered, opened, running, bench;
    UCHAR lines;
    WDFWAITLOCK gate;
    WDFWAITLOCK data;
    WDFQUEUE reads, writes, waits;
    WS_WORKER rx, reader, writer;
    SERIAL_BAUD_RATE baud;
    SERIAL_LINE_CONTROL line;
    SERIAL_HANDFLOW flow;
    SERIAL_CHARS chars;
    SERIAL_TIMEOUTS timeouts;
    ULONG mask, pending;
    ULONG head, used, generation;
    /* 写入队时增加，USB 完成和撤销时扣除。取消回调不获取 gate 或 data。 */
    LONG64 txPending;
    ULONG errors;
    BOOLEAN aborted;
    NTSTATUS fault;
    PUCHAR ring, in, out;
} WS_PORT;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(WS_PORT, PortOf)

/* gate 保护打开、关闭、上下电和设置。工作线程只获取 data，关停时可在 gate 内等线程退出。 */
VOID WsInitStream(WS_PORT *p);
VOID WsEnqueue(WS_PORT *p, WDFREQUEST request, BOOLEAN write, size_t length);
EVT_WDF_IO_QUEUE_IO_CANCELED_ON_QUEUE WsCancelWrite;
NTSTATUS WsCommStatus(WS_PORT *p, PSERIAL_STATUS state);
VOID WsDefaults(WS_PORT *p);
NTSTATUS WsStart(WS_PORT *p);
VOID WsStop(WS_PORT *p, BOOLEAN notifyDevice);
NTSTATUS WsSwitch(WS_PORT *p, UCHAR command, UCHAR arg);
NTSTATUS WsPurge(WS_PORT *p, ULONG flags);
NTSTATUS WsCoding(WS_PORT *p, ULONG baud, SERIAL_LINE_CONTROL line);
VOID WsSignal(WS_PORT *p, ULONG events);
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL WsIoctl;

static __inline NTSTATUS WsCommand(WS_PORT *p, UCHAR cmd, UCHAR arg)
{
    return p->bus.control(p->bus.header.Context, cmd, arg, NULL);
}
