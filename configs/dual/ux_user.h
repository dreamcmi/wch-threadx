/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ux_user.h
 * @brief CH32H417 的 USBX 全速或高速设备配置，批量端点使用应用缓冲区。
 */
#ifndef WCH_H417_UX_USER_H
#define WCH_H417_UX_USER_H

#define UX_DEVICE_SIDE_ONLY
#ifndef UX_MAX_SLAVE_CLASS_DRIVER
#define UX_MAX_SLAVE_CLASS_DRIVER 1
#endif
#ifndef UX_MAX_SLAVE_INTERFACES
#define UX_MAX_SLAVE_INTERFACES 2
#endif
#ifndef UX_MAX_DEVICE_INTERFACES
#define UX_MAX_DEVICE_INTERFACES 2
#endif
#ifndef UX_MAX_DEVICE_ENDPOINTS
#define UX_MAX_DEVICE_ENDPOINTS 3
#endif
#ifndef UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH
#define UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH 256
#endif
#ifndef UX_DEVICE_ENDPOINT_BUFFER_OWNER
#define UX_DEVICE_ENDPOINT_BUFFER_OWNER 1
#endif

/* V5F 运行时只把 DMA 数据放到与 USBHS 共享的 SRAM，使用前由应用或控制器写入。 */
#if defined(WCH_USBX_HS) && defined(Core_V5F)
#define WCH_USBHS_DMA __attribute__((section(".usb_dma"), aligned(32)))
#else
#define WCH_USBHS_DMA
#endif

#ifdef WCH_USBX_WINUSB
#define WCH_USBX_BULK
#elif !defined(WCH_USBX_CUSTOM_CLASSES)
#define UX_DEVICE_CLASS_CDC_ACM_TRANSMISSION_DISABLE
#define UX_DEVICE_CLASS_CDC_ACM_ZERO_COPY
#define UX_DEVICE_CLASS_CDC_ACM_WRITE_AUTO_ZLP
#endif
#define UX_PERIODIC_RATE TX_TIMER_TICKS_PER_SECOND

#endif
