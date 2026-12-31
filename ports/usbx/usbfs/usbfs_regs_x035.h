/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbfs_regs_x035.h
 * @brief CH32X033、CH32X035 和 CH643 的 USBFS 单缓冲寄存器。收发应答共用一个半字。
 */
#ifndef WCH_USBFS_REGS_X035_H
#define WCH_USBFS_REGS_X035_H

#if defined(WCH_USBX_CH643)
#include "ch643.h"
#include "ch643_usb.h"
#else
#include "ch32x035.h"
#include "ch32x035_usb.h"
#endif
#include <stddef.h>

typedef uint32_t WCH_DMA_ADDR;
typedef uint16_t WCH_TX_LENGTH;
#define WCH_FS_RESPONSE uint16_t
#define USBFS_EP3_ISO_MAX 64u

#define FS_IRQ_DISABLE() NVIC_DisableIRQ(USBFS_IRQn)
#define FS_IRQ_CLEAR() NVIC_ClearPendingIRQ(USBFS_IRQn)
#define FS_IRQ_ENABLE() NVIC_EnableIRQ(USBFS_IRQn)

/* 只有控制半字共用地址。读写 EP0 时保留另一方向的 DATA 位和应答。 */
#define UEP0_TX_CTRL UEP0_CTRL_H
#define UEP0_RX_CTRL UEP0_CTRL_H
#define FS_REG(name) USBFSD->name
#define FS_PACKET_NAK(status) (USBFSD->INT_FG & USBFS_U_IS_NAK)

/* DCD 按 EP0 起始地址加 4 × 端点号寻址，模式寄存器则按字节读写。 */
_Static_assert(sizeof(USBFSD->UEP4_1_MOD) == 1 && sizeof(USBFSD->UEP2_3_MOD) == 1,
               "USBFS mode register width");
#define CHECK_USBFS_EP(n)                                                                          \
    _Static_assert(offsetof(USBFSD_TypeDef, UEP##n##_DMA) == 0x10u + 4u * (n) &&                   \
                       sizeof(USBFSD->UEP##n##_DMA) == sizeof(WCH_DMA_ADDR) &&                     \
                       offsetof(USBFSD_TypeDef, UEP##n##_TX_LEN) == 0x20u + 4u * (n) &&            \
                       sizeof(USBFSD->UEP##n##_TX_LEN) == sizeof(WCH_TX_LENGTH) &&                 \
                       offsetof(USBFSD_TypeDef, UEP##n##_CTRL_H) == 0x22u + 4u * (n) &&            \
                       sizeof(USBFSD->UEP##n##_CTRL_H) == sizeof(WCH_FS_RESPONSE),                 \
                   "USBFS register mismatch: EP" #n)
CHECK_USBFS_EP(0);
CHECK_USBFS_EP(1);
CHECK_USBFS_EP(2);
CHECK_USBFS_EP(3);
#undef CHECK_USBFS_EP

_Static_assert((USBFS_UEP_T_TOG << 1) == USBFS_UEP_R_TOG &&
                   (USBFS_UEP_T_RES_ACK << 2) == USBFS_UEP_R_RES_ACK &&
                   (USBFS_UEP_T_RES_NONE << 2) == USBFS_UEP_R_RES_NONE &&
                   (USBFS_UEP_T_RES_NAK << 2) == USBFS_UEP_R_RES_NAK &&
                   (USBFS_UEP_T_RES_STALL << 2) == USBFS_UEP_R_RES_STALL,
               "USBFS OUT response and DATA bit positions");

/** @brief 将驱动保存的 IN 编码转换为接收控制位，关闭自动翻转。 */
static inline uint16_t fs_rx_bits(uint8_t state)
{
    return ((state & USBFS_UEP_T_TOG) << 1) | ((state & USBFS_UEP_T_RES_MASK) << 2);
}

static inline void ep0_tx(uint8_t state)
{
    USBFSD->UEP0_CTRL_H = (USBFSD->UEP0_CTRL_H & (USBFS_UEP_R_TOG | USBFS_UEP_R_RES_MASK)) | state;
}

static inline void ep0_rx(uint8_t state)
{
    USBFSD->UEP0_CTRL_H =
        (USBFSD->UEP0_CTRL_H & (USBFS_UEP_T_TOG | USBFS_UEP_T_RES_MASK)) | fs_rx_bits(state);
}

/** @brief 数据端点单向使用，另一方向始终保持 NAK。 */
static inline uint16_t fs_response_bits(uint8_t in, uint8_t state)
{
    return in ? (state | USBFS_UEP_R_RES_NAK) : (fs_rx_bits(state) | USBFS_UEP_T_RES_NAK);
}
#define response_bits(slot, state) fs_response_bits((slot)->in, (state))

/** @brief 与原厂 CH372Device 一致，按 INT_ST 的令牌字段识别 SETUP。 */
static inline UINT setup_pending(uint8_t status)
{
    return (status & USBFS_UIS_TOKEN_MASK) == USBFS_UIS_TOKEN_SETUP;
}

static inline void disable_extra_endpoints(void)
{
    USBFSD->UEP567_MOD = 0;
}

#endif
