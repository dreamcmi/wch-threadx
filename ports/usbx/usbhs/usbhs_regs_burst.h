/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbhs_regs_burst.h
 * @brief CH564、CH585 和 CH587 共用的 USBHS 突发 DMA 设备寄存器布局。
 * @details 各系列映射头对照 SDK 的地址宏或寄存器结构检查偏移和访问宽度，并绑定中断。
 */
#ifndef WCH_USBHS_REGS_BURST_H
#define WCH_USBHS_REGS_BURST_H

#include <stddef.h>
#include <stdint.h>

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
} WCH_USBHS_BURST_REGS;

#endif
