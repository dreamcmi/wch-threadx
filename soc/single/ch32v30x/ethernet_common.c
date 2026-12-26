/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ethernet_common.c
 * @brief CH32V307 和 CH32V317 共用的出厂地址读取、MDIO 读事务、MAC 复位和 DMA 帧格式。
 */
#include "ethernet.h"

_Static_assert(ETH_IRQn == 77, "CH32V30x ETH IRQ");

int wch_eth_phy_read(uint16_t address, uint16_t reg, uint16_t *value)
{
    /* EVT 的 ETH_ReadPHYRegister 超时返回零，与合法数据重合。沿用其分频和超时上限，
     * 在同一次事务中判定完成，避免超时后忙位恰好清零而误用数据。 */
    uint32_t mii = ETH->MACMIIAR;
    if (mii & ETH_MACMIIAR_MB)
        return 0;
    ETH->MACMIIAR = (mii & ETH_MACMIIAR_CR) | (((uint32_t)address << 11) & ETH_MACMIIAR_PA) |
                    (((uint32_t)reg << 6) & ETH_MACMIIAR_MR) | ETH_MACMIIAR_MB;
    uint32_t remaining = PHY_READ_TO;
    while (ETH->MACMIIAR & ETH_MACMIIAR_MB)
        if (!--remaining)
            return 0;

    uint16_t data = (uint16_t)ETH->MACMIIDR;
    if (data == 0xffffu)
        return 0;
    *value = data;
    return 1;
}

void wch_eth_mac(unsigned char mac[6])
{
    const volatile uint8_t *id = (const volatile uint8_t *)0x1FFFF7E8u;
    unsigned valid = 0;
    for (unsigned i = 0; i < 6; ++i)
    {
        mac[i] = id[5 - i];
        valid |= mac[i];
    }
    /* 未烧录的地址区可能全为 FF。直连示例使用本地单播地址，多板接交换机前须分别配置。 */
    if (!valid || (mac[0] & 1u))
    {
#ifdef WCH_NETX_V317
        static const unsigned char local[6] = {0x02, 0x57, 0x43, 0x48, 0x03, 0x17};
#else
        static const unsigned char local[6] = {0x02, 0x57, 0x43, 0x48, 0x03, 0x07};
#endif
        for (unsigned i = 0; i < 6; ++i)
            mac[i] = local[i];
    }
}

int wch_eth_configure_mac(const unsigned char mac[6])
{
    ETH_DeInit();
    ETH_SoftwareReset();
    uint32_t limit = 1000000u;
    while (ETH->DMABMR & ETH_DMABMR_SR)
        if (!--limit)
            return 0;

    /* HCLK = 96 MHz。沿用 MAC_RAW 的接收过滤，驱动检查每帧的错误位并扣除 FCS。 */
    ETH->MACMIIAR = ETH_MACMIIAR_CR_Div42;
    uint32_t mode = ETH_RetryTransmission_Disable | ETH_AutomaticPadCRCStrip_Disable;
#ifndef WCH_NETX_V317
    mode |= ETH_Internal_Pull_Up_Res_Enable;
#endif
    mode |= WCH_ETH_RX_CHECKSUM ? ETH_ChecksumOffload_Enable : ETH_ChecksumOffload_Disable;
    ETH->MACCR = mode;
    ETH->MACFFR = ETH_PassControlFrames_BlockAll | ETH_BroadcastFramesReception_Enable;
    uint32_t dma = ETH_ForwardErrorFrames_Enable | ETH_ForwardUndersizedGoodFrames_Enable;
#ifdef WCH_NETX_V317
    /* 只卸载接收校验和。发送由 NetX 完成校验，可在 FIFO 达到阈值时开始发送。 */
    dma |= ETH_TransmitStoreForward_Disable;
#else
    dma |= ETH_TransmitStoreForward_Enable;
#endif
    ETH->DMAOMR = dma;
    ETH->MACA0HR = ((uint32_t)mac[5] << 8) | mac[4];
    ETH->MACA0LR =
        ((uint32_t)mac[3] << 24) | ((uint32_t)mac[2] << 16) | ((uint32_t)mac[1] << 8) | mac[0];
    ETH->MMCTIMR = ETH_MMCTIMR_TGFM;
    ETH->MMCRIMR = ETH_MMCRIMR_RGUFM | ETH_MMCRIMR_RFCEM;
    return 1;
}
