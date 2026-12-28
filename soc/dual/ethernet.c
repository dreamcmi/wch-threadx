/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ethernet.c
 * @brief CH32H417 出厂 MAC 读取、MDIO 读事务、MAC 软复位与帧过滤配置。
 */
#include "ethernet.h"

_Static_assert(ETH_IRQn == 110, "CH32H417 ETH IRQ");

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
        static const unsigned char local[6] = {0x02, 0x57, 0x43, 0x48, 0x04, 0x17};
        for (unsigned i = 0; i < 6; ++i)
            mac[i] = local[i];
    }
}

int wch_eth_configure_mac(const unsigned char mac[6])
{
    /* CH32H417 须先释放 MACPHYCR 中的 PHY 复位和掉电，DMA 软复位才会结束。 */
    ETH_SoftwareReset();
    uint32_t limit = 1000000u;
    while (ETH->DMABMR & ETH_DMABMR_SR)
        if (!--limit)
            return 0;

    /* HCLK = 100 MHz，MDC 选 Div42（约 2.38 MHz）。驱动检查每帧错误位并扣除 FCS。 */
    ETH->MACMIIAR = ETH_MACMIIAR_CR_Div42;
    uint32_t mode = ETH_RetryTransmission_Disable | ETH_AutomaticPadCRCStrip_Disable;
    mode |= WCH_ETH_RX_CHECKSUM ? ETH_ChecksumOffload_Enable : ETH_ChecksumOffload_Disable;
    ETH->MACCR = mode;
    ETH->MACFFR = ETH_PassControlFrames_BlockAll | ETH_BroadcastFramesReception_Enable;
    /* 接收整帧存储转发。发送达到阈值即上链，保留第二帧操作以便流水发送。 */
    ETH->DMAOMR = ETH_ReceiveStoreForward_Enable | ETH_ForwardErrorFrames_Enable |
                  ETH_ForwardUndersizedGoodFrames_Enable | ETH_TransmitStoreForward_Disable |
                  ETH_SecondFrameOperate_Enable;
    ETH->MACA0HR = ((uint32_t)mac[5] << 8) | mac[4];
    ETH->MACA0LR =
        ((uint32_t)mac[3] << 24) | ((uint32_t)mac[2] << 16) | ((uint32_t)mac[1] << 8) | mac[0];
    ETH->MMCTIMR = ETH_MMCTIMR_TGFM;
    ETH->MMCRIMR = ETH_MMCRIMR_RGUFM | ETH_MMCRIMR_RFCEM;
    return 1;
}
