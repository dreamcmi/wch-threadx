/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbhs_regs_ch585.h
 * @brief 将 CH585M 的 USB2 设备寄存器映射到 USBHS 突发 DMA 驱动使用的寄存器布局。
 * @details 仅由突发驱动引入。CH585EVT-1.9 的 CH585SFR.h 按地址定义寄存器，没有 USBHSD 结构体。
 */
#ifndef WCH_USBHS_REGS_CH585_H
#define WCH_USBHS_REGS_CH585_H

#include "CH58x_common.h"
#include <stddef.h>

/* CH585SFR.h 的 UEP0_RX_LEN 是 0x7f 长度掩码，与下方的寄存器成员同名。 */
#undef UEP0_RX_LEN

typedef struct
{
    volatile uint8_t CONTROL, BASE_MODE, INT_EN, DEV_AD;
    uint8_t reserved04[4];
    volatile uint8_t INT_FG, INT_ST, MIS_ST;
    uint8_t reserved0b;
    volatile uint16_t FRAME_NO;
    uint16_t reserved0e;
    volatile uint16_t UEP_TX_EN, UEP_RX_EN, UEP_TX_TOG_AUTO, UEP_RX_TOG_AUTO;
    volatile uint8_t UEP_TX_BURST, UEP_TX_BURST_MODE, UEP_RX_BURST, UEP_RX_RES_MODE;
    uint32_t reserved1c;
    /* EP0 共用 DMA，EP1～EP7 的 RX、TX 地址分别连续排列，每项相隔 4 字节。 */
    volatile uint32_t UEP0_DMA;
    volatile uint32_t UEP1_RX_DMA, rx_dma_2_7[6];
    volatile uint32_t UEP1_TX_DMA, tx_dma_2_7[6];
    volatile uint32_t UEP0_MAX_LEN, max_len_1_7[7];
    volatile uint16_t UEP0_RX_LEN;
    uint16_t reserved7e;
    volatile uint16_t UEP1_RX_LEN, UEP1_RX_SIZE;
    volatile uint16_t rx_len_size_2_7[6][2];
    volatile uint16_t UEP0_TX_LEN;
    volatile uint8_t UEP0_TX_CTRL, UEP0_RX_CTRL;
    uint32_t reserveda0;
    volatile uint16_t UEP2_TX_LEN;
    uint8_t reserveda6[22];
    volatile uint16_t UEP_TX_ISO, UEP_RX_ISO;
} WCH_CH585_USBHS;

#define USBHSD ((WCH_CH585_USBHS *)(uintptr_t)&R8_USB2_CTRL)

/* 对照原厂地址和访问宽度检查每个入口。其余端点由驱动按 4 字节步长寻址。 */
#define CHECK_USBHS_REG(member, reg)                                                               \
    _Static_assert((uintptr_t)&R8_USB2_CTRL + offsetof(WCH_CH585_USBHS, member) ==                 \
                           (uintptr_t)&(reg) &&                                                    \
                       sizeof(USBHSD->member) == sizeof(reg),                                      \
                   "CH585 USBHS register mismatch: " #member)
CHECK_USBHS_REG(CONTROL, R8_USB2_CTRL);
CHECK_USBHS_REG(BASE_MODE, R8_USB2_BASE_MODE);
CHECK_USBHS_REG(INT_EN, R8_USB2_INT_EN);
CHECK_USBHS_REG(DEV_AD, R8_USB2_DEV_AD);
CHECK_USBHS_REG(INT_FG, R8_USB2_INT_FG);
CHECK_USBHS_REG(INT_ST, R8_USB2_INT_ST);
CHECK_USBHS_REG(MIS_ST, R8_USB2_MIS_ST);
CHECK_USBHS_REG(FRAME_NO, R16_USB2_FRAME_NO);
CHECK_USBHS_REG(UEP_TX_EN, R16_U2EP_TX_EN);
CHECK_USBHS_REG(UEP_RX_EN, R16_U2EP_RX_EN);
CHECK_USBHS_REG(UEP_TX_TOG_AUTO, R16_U2EP_T_TOG_AUTO);
CHECK_USBHS_REG(UEP_RX_TOG_AUTO, R16_U2EP_R_TOG_AUTO);
CHECK_USBHS_REG(UEP_TX_BURST, R8_U2EP_T_BURST);
CHECK_USBHS_REG(UEP_TX_BURST_MODE, R8_U2EP_T_BURST_MODE);
CHECK_USBHS_REG(UEP_RX_BURST, R8_U2EP_R_BURST);
CHECK_USBHS_REG(UEP_RX_RES_MODE, R8_U2EP_R_RES_MODE);
CHECK_USBHS_REG(UEP0_DMA, R32_U2EP0_DMA);
CHECK_USBHS_REG(UEP1_RX_DMA, R32_U2EP1_RX_DMA);
CHECK_USBHS_REG(UEP1_TX_DMA, R32_U2EP1_TX_DMA);
CHECK_USBHS_REG(UEP0_MAX_LEN, R32_U2EP0_MAX_LEN);
CHECK_USBHS_REG(UEP0_RX_LEN, R16_U2EP0_RX_LEN);
CHECK_USBHS_REG(UEP1_RX_LEN, R16_U2EP1_RX_LEN);
CHECK_USBHS_REG(UEP1_RX_SIZE, R16_U2EP1_R_SIZE);
CHECK_USBHS_REG(UEP0_TX_LEN, R16_U2EP0_T_LEN);
CHECK_USBHS_REG(UEP0_TX_CTRL, R8_U2EP0_TX_CTRL);
CHECK_USBHS_REG(UEP0_RX_CTRL, R8_U2EP0_RX_CTRL);
CHECK_USBHS_REG(UEP2_TX_LEN, R16_U2EP2_T_LEN);
CHECK_USBHS_REG(UEP_TX_ISO, R16_U2EP_T_ISO);
CHECK_USBHS_REG(UEP_RX_ISO, R16_U2EP_R_ISO);
#undef CHECK_USBHS_REG

#define USBHS_UEP0_T_EN RB_EP0_EN
#define USBHS_UEP0_R_EN RB_EP0_EN
#define USBHS_UEP1_R_EN RB_EP1_EN
#define USBHS_UEP2_T_EN RB_EP2_EN

#define HS_IRQ_DISABLE() PFIC_DisableIRQ(USB2_DEVICE_IRQn)
#define HS_IRQ_CLEAR() PFIC_ClearPendingIRQ(USB2_DEVICE_IRQn)
#define HS_IRQ_ENABLE() PFIC_EnableIRQ(USB2_DEVICE_IRQn)

#endif
