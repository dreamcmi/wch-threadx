/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ux_dcd_wch_usbfs_ch585.h
 * @brief CH585M USBFS 单缓冲寄存器。收发握手共用一个字节，SETUP 有独立的状态位。
 * @details 仅由 ux_dcd_wch_usbfs_single_buffer.c 引用，沿用 CH585EVT-1.9 的寄存器定义。
 */
#ifndef UX_DCD_WCH_USBFS_CH585_H
#define UX_DCD_WCH_USBFS_CH585_H

#include "CH58x_common.h"

#if defined(WCH_USBFS_ISO_IN) || defined(WCH_USBFS_FAST_IRQ)
#error "CH585 USBFS uses the regular ThreadX entry for bulk and interrupt endpoints"
#endif

/* 沿用 CH585SFR.h 的访问宽度。EP0 的 IN 和 OUT 控制位共用 R8_UEP0_CTRL。 */
#define FS_REG(name) CH585_FS_##name
#define CH585_FS_BASE_CTRL R8_USB_CTRL
#define CH585_FS_UDEV_CTRL R8_UDEV_CTRL
#define CH585_FS_INT_EN R8_USB_INT_EN
#define CH585_FS_DEV_ADDR R8_USB_DEV_AD
#define CH585_FS_MIS_ST R8_USB_MIS_ST
#define CH585_FS_INT_FG R8_USB_INT_FG
#define CH585_FS_INT_ST R8_USB_INT_ST
#define CH585_FS_RX_LEN R8_USB_RX_LEN
#define CH585_FS_UEP4_1_MOD R8_UEP4_1_MOD
#define CH585_FS_UEP2_3_MOD R8_UEP2_3_MOD
#define CH585_FS_UEP0_DMA R32_UEP0_DMA
#define CH585_FS_UEP0_TX_LEN R8_UEP0_T_LEN
#define CH585_FS_UEP0_TX_CTRL R8_UEP0_CTRL
#define CH585_FS_UEP0_RX_CTRL R8_UEP0_CTRL

/* EP1～3 的 DMA、发送长度和应答寄存器都按 EP0 基址加 4 × 端点号寻址。 */
#define CHECK_USBFS_EP(n)                                                                          \
    _Static_assert((uintptr_t)&R32_UEP##n##_DMA == (uintptr_t)&R32_UEP0_DMA + 4u * (n) &&          \
                       (uintptr_t)&R8_UEP##n##_T_LEN == (uintptr_t)&R8_UEP0_T_LEN + 4u * (n) &&    \
                       (uintptr_t)&R8_UEP##n##_CTRL == (uintptr_t)&R8_UEP0_CTRL + 4u * (n),        \
                   "CH585 USBFS register stride mismatch: EP" #n)
CHECK_USBFS_EP(1);
CHECK_USBFS_EP(2);
CHECK_USBFS_EP(3);
#undef CHECK_USBFS_EP

#define USBFS_IRQn USB_IRQn
#define NVIC_DisableIRQ PFIC_DisableIRQ
#define NVIC_ClearPendingIRQ PFIC_ClearPendingIRQ
#define NVIC_EnableIRQ PFIC_EnableIRQ

#define USBFS_UC_CLR_ALL RB_UC_CLR_ALL
#define USBFS_UC_RESET_SIE RB_UC_RESET_SIE
#define USBFS_UC_DMA_EN RB_UC_DMA_EN
#define USBFS_UC_INT_BUSY RB_UC_INT_BUSY
#define USBFS_UC_DEV_PU_EN RB_UC_DEV_PU_EN
#define USBFS_UD_PD_DIS RB_UD_PD_DIS
#define USBFS_UD_PORT_EN RB_UD_PORT_EN
#define USBFS_UMS_SIE_FREE RB_UMS_SIE_FREE
#define USBFS_UMS_SUSPEND RB_UMS_SUSPEND
#define USBFS_UIE_TRANSFER RB_UIE_TRANSFER
#define USBFS_UIE_BUS_RST RB_UIE_BUS_RST
#define USBFS_UIE_SUSPEND RB_UIE_SUSPEND
#define USBFS_UIF_TRANSFER RB_UIF_TRANSFER
#define USBFS_UIF_BUS_RST RB_UIF_BUS_RST
#define USBFS_UIF_SUSPEND RB_UIF_SUSPEND
#define USBFS_UIS_ENDP_MASK MASK_UIS_ENDP
#define USBFS_UIS_TOKEN_MASK MASK_UIS_TOKEN
#define USBFS_UIS_TOKEN_IN UIS_TOKEN_IN
#define USBFS_UIS_TOKEN_OUT UIS_TOKEN_OUT
#define USBFS_UIS_TOKEN_SETUP UIS_TOKEN_SETUP
#define USBFS_UIS_TOG_OK RB_UIS_TOG_OK
#define USBFS_UEP2_TX_EN RB_UEP2_TX_EN
#define USBFS_UEP2_RX_EN RB_UEP2_RX_EN
#define USBFS_UEP_T_TOG RB_UEP_T_TOG
#define USBFS_UEP_T_RES_NAK UEP_T_RES_NAK
#define USBFS_UEP_T_RES_STALL UEP_T_RES_STALL
#define USBFS_UEP_R_TOG RB_UEP_R_TOG
#define USBFS_UEP_R_RES_ACK UEP_R_RES_ACK

_Static_assert((RB_UEP_T_TOG << 1) == RB_UEP_R_TOG && (UEP_T_RES_NAK << 2) == UEP_R_RES_NAK &&
                   (UEP_T_RES_STALL << 2) == UEP_R_RES_STALL,
               "CH585 USBFS toggle and response encoding");

/** @brief 软件按 IN 编码保存状态，写 OUT 时分别移动 DATA 位和应答位。 */
static inline uint8_t fs_rx_bits(uint8_t state)
{
    return ((state & RB_UEP_T_TOG) << 1) | ((state & MASK_UEP_T_RES) << 2);
}

/** @brief EP0 双向共用控制寄存器。只改 IN，不覆盖 OUT 的 DATA 位和应答。 */
static inline void ep0_tx(uint8_t state)
{
    R8_UEP0_CTRL = (R8_UEP0_CTRL & (RB_UEP_R_TOG | MASK_UEP_R_RES)) | state;
}

/** @brief 只改 EP0 OUT，保留 IN 方向的应答和下一包 DATA 位。 */
static inline void ep0_rx(uint8_t state)
{
    R8_UEP0_CTRL = (R8_UEP0_CTRL & (RB_UEP_T_TOG | MASK_UEP_T_RES)) | fs_rx_bits(state);
}

#endif
