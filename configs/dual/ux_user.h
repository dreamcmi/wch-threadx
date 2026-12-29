/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ux_user.h
 * @brief CH32H417 的 USBX 全速或高速设备配置，批量端点使用应用缓冲区。
 */
#ifndef WCH_H417_UX_USER_H
#define WCH_H417_UX_USER_H

#include "../ux_device_common.h"

/* 控制请求分派和硬浮点抢占均需保留足够栈空间。 */
#define WCH_USBX_CONTROL_STACK_SIZE 4096u

/* V5F 运行时只把 DMA 数据放到与 USBHS 共享的 SRAM，使用前由应用或控制器写入。 */
#if defined(WCH_USBX_HS) && defined(Core_V5F)
#define WCH_USBHS_DMA __attribute__((section(".usb_dma"), aligned(32)))
#else
#define WCH_USBHS_DMA
#endif

#endif
