/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ws_protocol.h
 * @brief 板端与 Windows DLL 共用的 WinUsbSerial 接口协议。多字节字段均为小端。
 */
#ifndef WCH_WS_PROTOCOL_H
#define WCH_WS_PROTOCOL_H

enum
{
    WS_PORTS = 7,
    WS_PACKET = 512,
    WS_VERSION = 1,
    WS_CODING_SIZE = 7,
    WS_STATUS_SIZE = 24,
    WS_DTR = 1,
    WS_RTS = 2
};

/** @brief 接口 0 的厂商请求。wValue 高字节为通道号，低字节为参数。 */
enum
{
    WS_REQUEST_OUT = 0x41,
    WS_REQUEST_IN = 0xc1,
    WS_OPEN = 0x31,
    WS_LINES = 0x32,
    WS_CONFIG = 0x33,
    WS_STATUS = 0x34,
    WS_PURGE = 0x35,
    WS_BENCH = 0x36,
    WS_CLOSE = 0x37
};

#endif /* WCH_WS_PROTOCOL_H */
