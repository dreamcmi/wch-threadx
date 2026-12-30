/**
 * SPDX-License-Identifier: Apache-2.0
 * @file winusb_serial.h
 * @brief 单接口 WinUSB 的七路字节流。每路最多一个读线程、一个写线程。
 */
#ifndef WCH_WINUSB_SERIAL_H
#define WCH_WINUSB_SERIAL_H

#include "ux_example_common.h"
#include "ws_protocol.h"

/** @brief 仅在线程中使用。编号为 1～7，DTR 切换、清空或重新打开后原会话失效。 */
typedef struct
{
    UINT port;
    ULONG generation;
} ws_session_t;

/** @brief 等待本路打开并保存会话。每个方向只允许一个所有者。 */
UINT winusb_serial_wait(UINT port, ws_session_t *session);

/** @brief 查询当前会话的 DTR。会话失效时返回 0。 */
UINT winusb_serial_dtr(ws_session_t session);

/** @brief 接收一段数据。使用按 4 字节对齐的 DMA 缓冲，至少容纳一个最大包。
 *  @param capacity 可写容量。EP1 可按空闲间隔交付多包，其余各路一次交付一包。
 *  @param actual 成功时收到的字节数。
 *  @return USBX 完成码。阻塞到收到数据或会话结束。
 */
UINT winusb_serial_read(ws_session_t session, UCHAR *data, ULONG capacity, ULONG *actual);

/** @brief 从 4 字节对齐的 DMA 缓冲发送，阻塞到本路读完或会话结束。
 *  @return USBX 完成码。DTR 只控制应用层回显，应用可主动调用本函数发送。
 */
UINT winusb_serial_write(ws_session_t session, UCHAR *data, ULONG length);

#endif /* WCH_WINUSB_SERIAL_H */
