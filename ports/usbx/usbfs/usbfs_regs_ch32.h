/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbfs_regs_ch32.h
 * @brief CH32 系列 USBFS 单缓冲寄存器。IN 和 OUT 使用独立应答寄存器。
 * @details H4 的 EP1、EP2 发送长度按字节写入，EP3 单独按半字写入。其他型号按半字写入。
 */
#ifndef WCH_USBFS_REGS_CH32_H
#define WCH_USBFS_REGS_CH32_H

#ifdef WCH_USBX_H417
#include "ch32h417.h"
#include "ch32h417_usb.h"
typedef uint8_t WCH_TX_LENGTH;
#else
#if defined(WCH_USBX_V20X)
#include "ch32v20x.h"
#include "ch32v20x_usb.h"
#elif defined(WCH_USBX_V205)
#include "ch32v205.h"
#include "ch32v205_usb.h"
#elif defined(WCH_USBX_L103)
#include "ch32l103.h"
#include "ch32l103_usb.h"
#elif defined(WCH_USBX_M030)
#include "ch32m030.h"
#include "ch32m030_usb.h"
#elif defined(CH32V30x_D8) || defined(CH32V30x_D8C)
#include "ch32v30x.h"
#include "ch32v30x_usb.h"
#else
#error "Select a supported CH32 USBFS register layout"
#endif
typedef uint16_t WCH_TX_LENGTH;
#endif

typedef uint32_t WCH_DMA_ADDR;
/* 单向、单缓冲的 EP3 支持 10 位等时包长。 */
#define USBFS_EP3_ISO_MAX 1023u
#define FS_REG(name) USBFSD->name
#define FS_IRQ_DISABLE() NVIC_DisableIRQ(USBFS_IRQn)
#define FS_IRQ_CLEAR() NVIC_ClearPendingIRQ(USBFS_IRQn)
#define FS_IRQ_ENABLE() NVIC_EnableIRQ(USBFS_IRQn)

/* 共用驱动按 EP0 基址加 4 × 端点号访问 EP1～3。 */
_Static_assert((uintptr_t)&FS_REG(UEP3_DMA) == (uintptr_t)&FS_REG(UEP0_DMA) + 12u &&
                   (uintptr_t)&FS_REG(UEP3_TX_LEN) == (uintptr_t)&FS_REG(UEP0_TX_LEN) + 12u &&
                   (uintptr_t)&FS_REG(UEP3_TX_CTRL) == (uintptr_t)&FS_REG(UEP0_TX_CTRL) + 12u &&
                   (uintptr_t)&FS_REG(UEP3_RX_CTRL) == (uintptr_t)&FS_REG(UEP0_RX_CTRL) + 12u &&
                   sizeof(FS_REG(UEP3_TX_LEN)) == sizeof(uint16_t),
               "CH32 USBFS endpoint layout mismatch");
_Static_assert(USBFS_UEP_T_TOG == USBFS_UEP_R_TOG && USBFS_UEP_T_RES_ACK == USBFS_UEP_R_RES_ACK &&
                   USBFS_UEP_T_RES_NONE == USBFS_UEP_R_RES_NONE &&
                   USBFS_UEP_T_RES_NAK == USBFS_UEP_R_RES_NAK &&
                   USBFS_UEP_T_RES_STALL == USBFS_UEP_R_RES_STALL,
               "USBFS IN/OUT control bits must match");

#define response_bits(slot, state) (state)

static inline void ep0_tx(uint8_t state)
{
    USBFSD->UEP0_TX_CTRL = state;
}

static inline void ep0_rx(uint8_t state)
{
    USBFSD->UEP0_RX_CTRL = state;
}

#if defined(WCH_USBX_L103) || defined(WCH_USBX_M030) || defined(WCH_USBX_V205)
/* 不同 EVT 对 INT_ST[7] 的命名有差异。这三款的 INT_FG[7] 都表示 NAK。 */
#define FS_PACKET_NAK(status) (FS_REG(INT_FG) & USBFS_U_IS_NAK)
#else
#define FS_PACKET_NAK(status) ((status) & USBFS_UIS_IS_NAK)
#endif

#if defined(WCH_USBX_L103) || defined(WCH_USBX_V205)
/* L103RM 和 V205RM §20.2.1.6 还定义了 SETUP_ACT。与旧数据包同时挂起时，
 * 两个事件分开清除。M030RM §16.2.1.6 只用令牌 PID 表示 SETUP。 */
#define USBFS_SEPARATE_SETUP
#endif

static inline __attribute__((always_inline)) UINT setup_pending(uint8_t status)
{
#ifdef USBFS_SEPARATE_SETUP
    if ((status & 0x80u) && !FS_PACKET_NAK(status))
        return 1;
#endif
    return (status & USBFS_UIS_TOKEN_MASK) == USBFS_UIS_TOKEN_SETUP;
}

static inline void disable_extra_endpoints(void)
{
    FS_REG(UEP5_6_MOD) = 0;
    FS_REG(UEP7_MOD) = 0;
}

#endif
