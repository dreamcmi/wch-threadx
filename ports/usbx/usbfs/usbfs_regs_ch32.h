/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbfs_regs_ch32.h
 * @brief CH32H417 和 CH32V317 的 USBFS 单缓冲寄存器。IN 和 OUT 使用独立应答寄存器。
 * @details H417 的 EP1、EP2 发送长度按字节写入，EP3 单独按半字写入。V317 均按半字写入。
 */
#ifndef WCH_USBFS_REGS_CH32_H
#define WCH_USBFS_REGS_CH32_H

#ifdef WCH_USBX_H417
#include "ch32h417.h"
#include "ch32h417_usb.h"
typedef uint8_t WCH_TX_LENGTH;
#else
#include "ch32v30x.h"
#include "ch32v30x_usb.h"
typedef uint16_t WCH_TX_LENGTH;
#endif

typedef uint32_t WCH_DMA_ADDR;
#define FS_REG(name) USBFSD->name
#define FS_IRQ_DISABLE() NVIC_DisableIRQ(USBFS_IRQn)
#define FS_IRQ_CLEAR() NVIC_ClearPendingIRQ(USBFS_IRQn)
#define FS_IRQ_ENABLE() NVIC_EnableIRQ(USBFS_IRQn)

_Static_assert(USBFS_UEP_T_TOG == USBFS_UEP_R_TOG && USBFS_UEP_T_RES_ACK == USBFS_UEP_R_RES_ACK &&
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

static inline __attribute__((always_inline)) UINT setup_pending(uint8_t status)
{
    return (status & USBFS_UIS_TOKEN_MASK) == USBFS_UIS_TOKEN_SETUP;
}

#define FS_PACKET_NAK(status) ((status) & USBFS_UIS_IS_NAK)

static inline void disable_extra_endpoints(void)
{
    FS_REG(UEP5_6_MOD) = 0;
    FS_REG(UEP7_MOD) = 0;
}

#endif
