/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ux_user.h
 * @brief V317、X315、CH585M 和 CH592F 的 USBX 设备栈，批量传输使用应用缓冲区。
 */
#ifndef WCH_UX_USER_H
#define WCH_UX_USER_H

#include "../ux_device_common.h"

#ifdef WCH_USBX_CH585
#define WCH_USBHS_DMA
#define WCH_USBX_CONTROL_STACK_SIZE 3072u
#elif defined(WCH_USBX_X315)
/* X315 普通 SRAM 可直接用于 DMA。连续回显只注册 CDC ACM，给收发块多留 2 KiB。 */
#define WCH_USBHS_DMA
#ifdef WCH_USBX_CDC_STREAM
#define WCH_USBX_CONTROL_STACK_SIZE 2048u
#else
#define WCH_USBX_CONTROL_STACK_SIZE 4096u
#endif
#elif (defined(WCH_USBX_FS) || defined(WCH_USBX_DUAL)) && defined(__OPTIMIZE__)
#define WCH_USBX_CONTROL_STACK_SIZE 1024u
#else
/* V317 高速口和未优化的全速口为控制请求和中断现场保留 1.5 KiB。 */
#define WCH_USBX_CONTROL_STACK_SIZE 1536u
#endif

#endif
