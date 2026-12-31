/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbfs_regs_ch5xx.h
 * @brief CH57x、CH58x、CH59x 和 CH32V103 的 USBFS 单缓冲寄存器。收发共用控制字节。
 * @details 端点 DMA 地址按各系列原厂 USB 设备驱动使用的宽度写入。
 */
#ifndef WCH_USBFS_REGS_CH5XX_H
#define WCH_USBFS_REGS_CH5XX_H

#ifdef WCH_USBX_V103
#include "ch32v10x.h"
#include "ch32v10x_usb.h"
#else
#include "wch_device.h"
#include WCH_CHIP_HEADER
#endif

#ifdef WCH_USBFS_FAST_IRQ
#error "USBFS with shared endpoint controls requires the regular ThreadX entry"
#endif

#ifdef WCH_USBX_V103
/* CH32xRM V2.0 §21.2.2.5。只有单方向、单缓冲的 EP3 允许等时长包。 */
#define USBFS_EP3_ISO_MAX 1023u
#else
#define USBFS_EP3_ISO_MAX 64u
#endif

/* CH583DS1 §17.2。两路全速控制器布局相同，但寄存器、DMA 和中断各自独立。 */
#ifdef WCH_USBX_FS2
#ifndef WCH_USBX_CH583
#error "A second full-speed controller requires CH582 or CH583"
#endif
#define CH5XX_FS_IRQ USB2_IRQn
#define CH5XX_USB_REG(name) R8_USB2_##name
#define CH5XX_FS_UDEV_CTRL R8_U2DEV_CTRL
#define CH5XX_FS_UEP4_1_MOD R8_U2EP4_1_MOD
#define CH5XX_FS_UEP2_3_MOD R8_U2EP2_3_MOD
#define CH5XX_FS_UEP567_MOD R8_U2EP567_MOD
#define CH5XX_EP_LEN(n) R8_U2EP##n##_T_LEN
#define CH5XX_EP_CTRL(n) R8_U2EP##n##_CTRL
#define CH5XX_DMA16(n) R16_U2EP##n##_DMA
#else
#define CH5XX_USB_REG(name) R8_USB_##name
#define CH5XX_FS_UDEV_CTRL R8_UDEV_CTRL
#define CH5XX_FS_UEP4_1_MOD R8_UEP4_1_MOD
#define CH5XX_FS_UEP2_3_MOD R8_UEP2_3_MOD
#ifdef WCH_USBX_V103
/* CH32xRM §21.2.2。EP0 发送长度用字节，EP1～3 发送长度和接收长度用半字。 */
#define CH5XX_EP_LEN(n) R16_UEP##n##_T_LEN
#else
#define CH5XX_FS_IRQ USB_IRQn
#define CH5XX_FS_UEP567_MOD R8_UEP567_MOD
#define CH5XX_EP_LEN(n) R8_UEP##n##_T_LEN
#endif
#define CH5XX_EP_CTRL(n) R8_UEP##n##_CTRL
#define CH5XX_DMA16(n) R16_UEP##n##_DMA
#endif

#if defined(WCH_USBX_CH572) || defined(WCH_USBX_CH573) || defined(WCH_USBX_CH583) ||               \
    defined(WCH_USBX_CH592) || defined(WCH_USBX_CH595) || defined(WCH_USBX_V103)
#define WCH_USBFS_DMA_WINDOW
typedef uint16_t WCH_DMA_ADDR;
#define FS_EP_DMA(n) CH5XX_DMA16(n)
/* CH571/573 的 BA_RAM 是 DMA 地址基准，实际可用的 18 KiB SRAM 从偏移 0x3800 开始。 */
#ifdef WCH_USBX_V103
#define FS_RAM_BASE SRAM_BASE
#else
#define FS_RAM_BASE BA_RAM
#endif
#ifdef WCH_USBX_CH573
#define FS_RAM_OFFSET 0x3800u
#else
#define FS_RAM_OFFSET 0u
#endif
_Static_assert(((uintptr_t)FS_RAM_BASE & 0xffffu) == 0 &&
                   FS_RAM_OFFSET + WCH_RAM_KB * 1024u <= 65536u,
               "USBFS DMA window");

/** @brief DMA 寄存器仅接收地址低 16 位，提交前检查整段缓冲都在可用 SRAM 内。 */
static inline UINT fs_dma_valid(const UCHAR *data, ULONG length)
{
    const uintptr_t offset = (uintptr_t)data - ((uintptr_t)FS_RAM_BASE + FS_RAM_OFFSET);
    const uintptr_t size = WCH_RAM_KB * 1024u;
    return offset < size && length <= size - offset;
}
#undef FS_RAM_OFFSET
#undef FS_RAM_BASE
#elif defined(WCH_USBX_CH581) || defined(WCH_USBX_CH585) || defined(WCH_USBX_CH587)
typedef uint32_t WCH_DMA_ADDR;
#define FS_EP_DMA(n) R32_UEP##n##_DMA
#else
#error "Select a supported CH5xx USBFS device"
#endif

#ifdef WCH_USBX_V103
typedef uint16_t WCH_TX_LENGTH;
#define CH5XX_FS_RX_LEN R16_USB_RX_LEN
#define CH5XX_FS_UEP0_TX_LEN R8_UEP0_T_LEN
#define FS_IRQ_DISABLE() NVIC_DisableIRQ(USBFS_IRQn)
#define FS_IRQ_CLEAR() NVIC_ClearPendingIRQ(USBFS_IRQn)
#define FS_IRQ_ENABLE() NVIC_EnableIRQ(USBFS_IRQn)
#else
typedef uint8_t WCH_TX_LENGTH;
#define CH5XX_FS_RX_LEN CH5XX_USB_REG(RX_LEN)
#define CH5XX_FS_UEP0_TX_LEN CH5XX_EP_LEN(0)
#define FS_IRQ_DISABLE() PFIC_DisableIRQ(CH5XX_FS_IRQ)
#define FS_IRQ_CLEAR() PFIC_ClearPendingIRQ(CH5XX_FS_IRQ)
#define FS_IRQ_ENABLE() PFIC_EnableIRQ(CH5XX_FS_IRQ)
#endif

/* 每个控制器的 EP0 收发控制位共用一个字节。 */
#define FS_REG(name) CH5XX_FS_##name
#define CH5XX_FS_BASE_CTRL CH5XX_USB_REG(CTRL)
#define CH5XX_FS_INT_EN CH5XX_USB_REG(INT_EN)
#define CH5XX_FS_DEV_ADDR CH5XX_USB_REG(DEV_AD)
#define CH5XX_FS_MIS_ST CH5XX_USB_REG(MIS_ST)
#define CH5XX_FS_INT_FG CH5XX_USB_REG(INT_FG)
#define CH5XX_FS_INT_ST CH5XX_USB_REG(INT_ST)
#define CH5XX_FS_UEP0_DMA FS_EP_DMA(0)
#define CH5XX_FS_UEP0_TX_CTRL CH5XX_EP_CTRL(0)
#define CH5XX_FS_UEP0_RX_CTRL CH5XX_EP_CTRL(0)

/* EP1～3 的 DMA、发送长度和应答寄存器都按 EP0 基址加 4 × 端点号寻址。 */
#define CHECK_USBFS_EP(n)                                                                          \
    _Static_assert((uintptr_t)&FS_EP_DMA(n) == (uintptr_t)&FS_EP_DMA(0) + 4u * (n) &&              \
                       sizeof(FS_EP_DMA(n)) == sizeof(WCH_DMA_ADDR) &&                             \
                       (uintptr_t)&CH5XX_EP_LEN(n) ==                                              \
                           (uintptr_t)&FS_REG(UEP0_TX_LEN) + 4u * (n) &&                           \
                       sizeof(CH5XX_EP_LEN(n)) == sizeof(WCH_TX_LENGTH) &&                         \
                       (uintptr_t)&CH5XX_EP_CTRL(n) == (uintptr_t)&CH5XX_EP_CTRL(0) + 4u * (n),    \
                   "CH5xx USBFS register mismatch: EP" #n)
CHECK_USBFS_EP(1);
CHECK_USBFS_EP(2);
CHECK_USBFS_EP(3);
#undef CHECK_USBFS_EP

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
#define USBFS_UEP_T_RES_NONE UEP_T_RES_TOUT
#define USBFS_UEP_T_RES_NAK UEP_T_RES_NAK
#define USBFS_UEP_T_RES_STALL UEP_T_RES_STALL
#define USBFS_UEP_R_TOG RB_UEP_R_TOG
#define USBFS_UEP_R_RES_ACK UEP_R_RES_ACK

_Static_assert((RB_UEP_T_TOG << 1) == RB_UEP_R_TOG && (UEP_T_RES_ACK << 2) == UEP_R_RES_ACK &&
                   (UEP_T_RES_TOUT << 2) == UEP_R_RES_TOUT &&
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
    CH5XX_EP_CTRL(0) = (CH5XX_EP_CTRL(0) & (RB_UEP_R_TOG | MASK_UEP_R_RES)) | state;
}

/** @brief 只改 EP0 OUT，保留 IN 方向的应答和下一包 DATA 位。 */
static inline void ep0_rx(uint8_t state)
{
    CH5XX_EP_CTRL(0) = (CH5XX_EP_CTRL(0) & (RB_UEP_T_TOG | MASK_UEP_T_RES)) | fs_rx_bits(state);
}

/** @brief 数据端点只启用一个方向，共用应答寄存器的另一方向始终保持 NAK。 */
static inline uint8_t fs_response_bits(uint8_t in, uint8_t state)
{
    return in ? (state | UEP_R_RES_NAK) : (fs_rx_bits(state) | UEP_T_RES_NAK);
}
#define response_bits(slot, state) fs_response_bits((slot)->in, (state))

#ifdef WCH_USBX_V103
/* V103 的 INT_ST 最高位是 NAK，SETUP 由令牌字段区分。 */
static inline UINT setup_pending(uint8_t status)
{
    return (status & MASK_UIS_TOKEN) == UIS_TOKEN_SETUP;
}
#define FS_PACKET_NAK(status) ((status) & RB_UIS_IS_NAK)

static inline void disable_extra_endpoints(void)
{
    R8_UEP5_6_MOD = 0;
    R8_UEP7_MOD = 0;
}
#else
/* token 0x30 表示空闲，SETUP_ACT 可与上一次 IN 或 OUT 同时挂起。 */
#define USBFS_SEPARATE_SETUP
static inline __attribute__((always_inline)) UINT setup_pending(uint8_t status)
{
    return status & RB_UIS_SETUP_ACT;
}

/** @brief INT_ST 最高位指示 SETUP，NAK 状态位在 INT_FG。 */
#define FS_PACKET_NAK(status) (FS_REG(INT_FG) & RB_U_IS_NAK)

static inline void disable_extra_endpoints(void)
{
#ifndef WCH_USBX_CH573
    /* CH571/573 只有 EP0～4，偏移 0x0E 是保留位置。 */
    FS_REG(UEP567_MOD) = 0;
#endif
}
#endif

#endif
