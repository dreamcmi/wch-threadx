/**
 * SPDX-License-Identifier: Apache-2.0
 * @file device.h
 * @brief 回显线程、设备生命周期和所选 USBX 设备类之间的接口。
 */
#ifndef WCH_USB_ECHO_DEVICE_H
#define WCH_USB_ECHO_DEVICE_H

#include "ux_api.h"

enum
{
    DATA_OUT = 0x01,
    DATA_IN = 0x82
};

/** @brief 由接收线程调用一次。初始化 USBX、设备类和控制器，期间可能休眠。 */
void usb_echo_start(void);

/** @brief 阻塞到设备类就绪，返回当前连接代号。 */
ULONG usb_echo_wait_ready(void);

/** @brief 仅当设备仍使用接收该块时的配置时返回真。 */
UINT usb_echo_is_current(ULONG session);

/** @brief 类驱动准备好收发端点后，在控制线程中通知接收线程。 */
void usb_echo_activate(void);

/** @brief 使旧连接排队的块失效。重复撤销时返回假。 */
UINT usb_echo_deactivate(void);

/* 以下三个函数由 cdc_acm.c 或 winusb.c 提供，构建时二选一。 */

/** @brief 将设备类注册到配置 1、接口 0。 */
void usb_echo_register(void);

/** @brief 同步读一个 DMA 块，返回 USBX 状态。超时时 actual 仍可能非零。 */
UINT usb_echo_read(UCHAR *data, ULONG capacity, ULONG *actual);

/** @brief 同步写一个 DMA 块，返回 USBX 状态。返回前不得复用 data。 */
UINT usb_echo_write(UCHAR *data, ULONG length, ULONG *actual);

#endif
