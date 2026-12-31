/**
 * SPDX-License-Identifier: Apache-2.0
 * @file transport.h
 * @brief 父设备和 COM 功能驱动之间的内核接口。每个 PDO 固定绑定一对管道。
 */
#pragma once
#include <ntifs.h>
#include <wdf.h>
#include <ntstrsafe.h>
#include "../ws_protocol.h"

#define WS_INTERFACE_VERSION 1
#define WS_CHILD_ID L"WchWs7\\Channel"
#define WS_CHUNK (64u * 1024u)
static const GUID WsTransportGuid = {
    0x29316b9c, 0x6677, 0x49e2, {0x89, 0x5e, 0x86, 0xba, 0x9c, 0x7a, 0x31, 0xe0}};

/**
 * @brief 子设备在 PrepareHardware 取得接口，在 ReleaseHardware 归还引用。
 * 两个入口只可在 PASSIVE_LEVEL 调用。传输缓冲容量为 WS_CHUNK，完成前必须驻留且不得复用。
 * Context 由父驱动生成，子驱动不直接操作父驱动的 WDF 对象。
 */
typedef struct
{
    INTERFACE header;
    UCHAR channel;
    NTSTATUS (*control)(PVOID context, UCHAR command, UCHAR value, UCHAR *coding);
    NTSTATUS (*transfer)(PVOID context, BOOLEAN write, PUCHAR data, ULONG length, PKEVENT stop,
                         PIRP owner, ULONGLONG deadline, PULONG actual);
} WS_TRANSPORT;
