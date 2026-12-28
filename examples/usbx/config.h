/**
 * SPDX-License-Identifier: Apache-2.0
 * @file config.h
 * @brief 每个 USB 控制器的回显参数。容量、块长和线程栈均以字节为单位。
 */
#ifndef WCH_USB_ECHO_CONFIG_H
#define WCH_USB_ECHO_CONFIG_H

#include "ux_api.h"

/* 每个构建只选一行。V317 双口的两个实例共用 32 KiB SRAM，需分别控制预算。 */
/* clang-format off */
enum
{
#if defined(WCH_USBX_H417) && defined(WCH_USBX_HS)
    BLOCKS = 2, BLOCK_SIZE = 8192,  POOL_SIZE = 16384, RX_STACK = 4096, TX_STACK = 4096,
#elif defined(WCH_USBX_H417)
    BLOCKS = 4, BLOCK_SIZE = 1024,  POOL_SIZE = 8192, RX_STACK = 4096, TX_STACK = 4096,
#elif defined(WCH_USBX_DUAL) && defined(WCH_USBX_FS) && defined(__OPTIMIZE__)
    BLOCKS = 2, BLOCK_SIZE = 768,   POOL_SIZE = 2304, RX_STACK = 1024, TX_STACK = 1024,
#elif defined(WCH_USBX_DUAL) && defined(WCH_USBX_FS)
    BLOCKS = 2, BLOCK_SIZE = 768,   POOL_SIZE = 2304, RX_STACK = 1536, TX_STACK = 1536,
#elif defined(WCH_USBX_DUAL) && defined(__OPTIMIZE__)
    BLOCKS = 2, BLOCK_SIZE = 6144,  POOL_SIZE = 2048, RX_STACK = 1024, TX_STACK = 1024,
#elif defined(WCH_USBX_DUAL)
    BLOCKS = 2, BLOCK_SIZE = 4608,  POOL_SIZE = 2048, RX_STACK = 1536, TX_STACK = 1536,
#elif defined(WCH_USBX_FS)
    BLOCKS = 3, BLOCK_SIZE = 1024,  POOL_SIZE = 2304, RX_STACK = 1536, TX_STACK = 1536,
#elif defined(TX_ENABLE_EVENT_TRACE)
    BLOCKS = 3, BLOCK_SIZE = 3072,  POOL_SIZE = 3072, RX_STACK = 1536, TX_STACK = 1536,
#elif defined(WCH_USBX_BULK) && defined(__OPTIMIZE__)
    BLOCKS = 2, BLOCK_SIZE = 10240, POOL_SIZE = 2048, RX_STACK = 1024, TX_STACK = 1024,
#else
    BLOCKS = 2, BLOCK_SIZE = 9216,  POOL_SIZE = 3072, RX_STACK = 1536, TX_STACK = 1024,
#endif
    CONTROL_PRIORITY = 3,
#if defined(WCH_USBX_DUAL) && defined(WCH_USBX_FS)
    RX_PRIORITY = 7,
#else
    RX_PRIORITY = 5,
#endif
    TX_PRIORITY = RX_PRIORITY + 1
};
/* clang-format on */

#ifdef WCH_USBX_H417
/* 首包前阻塞，后续满包由 TIM6 检测空闲。 */
#define READ_TIMEOUT UX_WAIT_FOREVER
#else
/* V317 在两个节拍后交付已经收到的整包。 */
#define READ_TIMEOUT 2u
#endif

#ifdef WCH_USBX_FS
_Static_assert(BLOCK_SIZE % 64 == 0, "USBFS OUT blocks must hold full packets");
#else
_Static_assert(BLOCK_SIZE % 512 == 0, "USBHS OUT blocks must hold full packets");
#endif
_Static_assert(RX_STACK >= TX_MINIMUM_STACK && TX_STACK >= TX_MINIMUM_STACK, "USB thread stack");

#endif
