/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbfs_regs_ch5xx.h
 * @brief CH585M、CH592F 的 USBFS 单缓冲寄存器。收发握手共用一个字节，SETUP 有独立状态位。
 * @details 沿用 CH585EVT-1.9 和 CH592EVT-1.9 定义的寄存器访问宽度。
 */
#ifndef WCH_USBFS_REGS_CH5XX_H
#define WCH_USBFS_REGS_CH5XX_H

#include "wch_device.h"
#include WCH_CHIP_HEADER

#if defined(WCH_USBFS_ISO_IN) || defined(WCH_USBFS_FAST_IRQ)
#error "CH585 and CH592 USBFS use the regular ThreadX entry for bulk and interrupt endpoints"
#endif

#if defined(WCH_USBX_CH592)
#define WCH_USBFS_DMA_WINDOW
typedef uint16_t WCH_DMA_ADDR;
#define FS_EP_DMA(n) R16_UEP##n##_DMA
_Static_assert(((uintptr_t)BA_RAM & 0xffffu) == 0 && WCH_RAM_KB <= 64, "CH592 USBFS DMA window");

/** @brief CH592 只写入地址低 16 位，提交前排除可能映射到其他 SRAM 缓冲区的越界请求。 */
static inline UINT fs_dma_valid(const UCHAR *data, ULONG length)
{
    const uintptr_t offset = (uintptr_t)data - (uintptr_t)BA_RAM;
    const uintptr_t size = WCH_RAM_KB * 1024u;
    return offset < size && length <= size - offset;
}
#else
typedef uint32_t WCH_DMA_ADDR;
#define FS_EP_DMA(n) R32_UEP##n##_DMA
#endif

typedef uint8_t WCH_TX_LENGTH;

/* EP0 的 IN 和 OUT 控制位共用 R8_UEP0_CTRL。 */
#define FS_REG(name) CH5XX_FS_##name
#define CH5XX_FS_BASE_CTRL R8_USB_CTRL
#define CH5XX_FS_UDEV_CTRL R8_UDEV_CTRL
#define CH5XX_FS_INT_EN R8_USB_INT_EN
#define CH5XX_FS_DEV_ADDR R8_USB_DEV_AD
#define CH5XX_FS_MIS_ST R8_USB_MIS_ST
#define CH5XX_FS_INT_FG R8_USB_INT_FG
#define CH5XX_FS_INT_ST R8_USB_INT_ST
#define CH5XX_FS_RX_LEN R8_USB_RX_LEN
#define CH5XX_FS_UEP4_1_MOD R8_UEP4_1_MOD
#define CH5XX_FS_UEP2_3_MOD R8_UEP2_3_MOD
#define CH5XX_FS_UEP0_DMA FS_EP_DMA(0)
#define CH5XX_FS_UEP0_TX_LEN R8_UEP0_T_LEN
#define CH5XX_FS_UEP0_TX_CTRL R8_UEP0_CTRL
#define CH5XX_FS_UEP0_RX_CTRL R8_UEP0_CTRL

/* EP1～3 的 DMA、发送长度和应答寄存器都按 EP0 基址加 4 × 端点号寻址。 */
#define CHECK_USBFS_EP(n)                                                                          \
    _Static_assert((uintptr_t)&FS_EP_DMA(n) == (uintptr_t)&FS_EP_DMA(0) + 4u * (n) &&              \
                       sizeof(FS_EP_DMA(n)) == sizeof(WCH_DMA_ADDR) &&                             \
                       (uintptr_t)&R8_UEP##n##_T_LEN == (uintptr_t)&R8_UEP0_T_LEN + 4u * (n) &&    \
                       (uintptr_t)&R8_UEP##n##_CTRL == (uintptr_t)&R8_UEP0_CTRL + 4u * (n),        \
                   "CH5xx USBFS register mismatch: EP" #n)
CHECK_USBFS_EP(1);
CHECK_USBFS_EP(2);
CHECK_USBFS_EP(3);
#undef CHECK_USBFS_EP

#define FS_IRQ_DISABLE() PFIC_DisableIRQ(USB_IRQn)
#define FS_IRQ_CLEAR() PFIC_ClearPendingIRQ(USB_IRQn)
#define FS_IRQ_ENABLE() PFIC_EnableIRQ(USB_IRQn)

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
#define USBFS_UEP_T_RES_ACK UEP_T_RES_ACK
#define USBFS_UEP_T_RES_NAK UEP_T_RES_NAK
#define USBFS_UEP_T_RES_STALL UEP_T_RES_STALL
#define USBFS_UEP_R_TOG RB_UEP_R_TOG
#define USBFS_UEP_R_RES_ACK UEP_R_RES_ACK

_Static_assert((RB_UEP_T_TOG << 1) == RB_UEP_R_TOG && (UEP_T_RES_ACK << 2) == UEP_R_RES_ACK &&
                   (UEP_T_RES_NAK << 2) == UEP_R_RES_NAK &&
                   (UEP_T_RES_STALL << 2) == UEP_R_RES_STALL,
               "CH5xx USBFS toggle and response encoding");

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

/** @brief 数据端点只启用一个方向，共用应答寄存器的另一方向始终保持 NAK。 */
static inline uint8_t fs_response_bits(uint8_t in, uint8_t state)
{
    return in ? (state | UEP_R_RES_NAK) : (fs_rx_bits(state) | UEP_T_RES_NAK);
}
#define response_bits(slot, state) fs_response_bits((slot)->in, (state))

/* token 0x30 表示空闲，SETUP_ACT 可与上一次 IN 或 OUT 同时挂起。 */
#define USBFS_SEPARATE_SETUP
static inline __attribute__((always_inline)) UINT setup_pending(uint8_t status)
{
    return status & RB_UIS_SETUP_ACT;
}

/** @brief INT_ST 最高位指示 SETUP，NAK 状态位在 INT_FG。 */
#define FS_PACKET_NAK(status) (R8_USB_INT_FG & RB_U_IS_NAK)

static inline void disable_extra_endpoints(void)
{
    R8_UEP567_MOD = 0;
}

#endif
