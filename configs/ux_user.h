/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ux_user.h
 * @brief CH32H417、CH32X315、CH32V317、CH585M 和 CH592F 的 USBX 缓冲配置与 CDC ACM 策略。
 */
#ifndef WCH_UX_USER_H
#define WCH_UX_USER_H

/* 旧 V317 双口工程曾为两个端口选择不同设备类，忽略旧宏会误配全速口。 */
#ifdef WCH_USBX_DUAL
#error "WCH_USBX_DUAL is obsolete. Build separate WCH_USBX_FS and WCH_USBX_HS images."
#endif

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

#ifdef WCH_USBX_WINUSB
#define WCH_USBX_BULK
#elif !defined(WCH_USBX_CUSTOM_CLASSES)
#define UX_DEVICE_CLASS_CDC_ACM_TRANSMISSION_DISABLE
#define UX_DEVICE_CLASS_CDC_ACM_ZERO_COPY
/* 连续回显由发送线程在数据流末尾补 ZLP，避免每个 DMA 块都结束主机读请求。 */
#ifndef WCH_USBX_CDC_STREAM
#define UX_DEVICE_CLASS_CDC_ACM_WRITE_AUTO_ZLP
#endif
#endif
#define UX_PERIODIC_RATE TX_TIMER_TICKS_PER_SECOND

/* 控制线程栈按设备类和芯片分配。X315 连续回显只注册 CDC ACM，省下 2 KiB 给收发块。 */
#if defined(WCH_SOC_CH32H4)
#define WCH_USBX_CONTROL_STACK_SIZE 4096u
#elif defined(WCH_USBX_CH585)
#define WCH_USBX_CONTROL_STACK_SIZE 3072u
#elif defined(WCH_USBX_X315) && defined(WCH_USBX_CDC_STREAM)
#define WCH_USBX_CONTROL_STACK_SIZE 2048u
#elif defined(WCH_USBX_X315)
#define WCH_USBX_CONTROL_STACK_SIZE 4096u
#elif defined(WCH_USBX_FS) && defined(__OPTIMIZE__)
#define WCH_USBX_CONTROL_STACK_SIZE 1024u
#else
#define WCH_USBX_CONTROL_STACK_SIZE 1536u
#endif

/* H4 的 V5F 运行高速设备时，DMA 缓冲区必须放在 USBHS 可访问的共享 SRAM 中。 */
#if defined(WCH_SOC_CH32H4) && defined(WCH_USBX_HS) && defined(Core_V5F)
#define WCH_USBHS_DMA __attribute__((section(".usb_dma"), aligned(32)))
#elif defined(WCH_USBX_CH569)
/* CH565W 和 CH569W 的 USBHS 只访问 RAMX，DMA 地址低四位必须为零。 */
#define WCH_USBHS_DMA __attribute__((section(".usb_dma"), aligned(16)))
#else
#define WCH_USBHS_DMA
#endif

#endif
