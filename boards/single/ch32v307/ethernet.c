/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ethernet.c
 * @brief 对照 CH32V307EVT-3.22 的 ETH/MAC_RAW 实现片内 10M PHY 协商。
 */
#include "ethernet.h"
#include "platform.h"
#include "ch32v30x_dbgmcu.h"
#include "ch32v30x_eth.h"
#include "ch32v30x_rcc.h"

enum
{
    PHY_ADDR = 1,
    PN_NORMAL = 0,
    PN_REVERSE = 4,
    PN_AUTO = 8,
    PN_MASK = 12,
    TR_MASK = 3,
    SELECTOR = 31,
    POLL_MS = 50
};

/* 仅由驱动串行访问。时间基于本核 1 kHz 硬件节拍，避免改写 SysTick。 */
static struct
{
    uint32_t since, random;
    uint8_t delay, revision, linked, detecting;
    uint8_t tr, polarity, attempts, absent, pending, parallel, reversed;
} phy;

/** @brief 清除本次协商状态，保留芯片版本和直连非自协商设备的极性选择。 */
static int reset_phy(void)
{
    phy.linked = phy.detecting = 0;
    phy.tr = phy.attempts = phy.absent = phy.pending = 0;
    phy.polarity = PN_AUTO;
    phy.delay = POLL_MS;
    phy.since = wch_ticks;
    return ETH_WritePHYRegister(PHY_ADDR, PHY_BCR, PHY_Reset) &&
           ETH_WritePHYRegister(PHY_ADDR, PHY_MDIX, PN_AUTO);
}

void wch_eth_stop(void)
{
    ETH_DeInit();
    EXTEN->EXTEN_CTR &= ~EXTEN_ETH_10M_EN;
}

int wch_eth_init(const unsigned char mac[6])
{
    _Static_assert(HSE_VALUE == 8000000u, "V307 Ethernet requires 8 MHz HSE");
    RCC_AHBPeriphClockCmd(
        RCC_AHBPeriph_ETH_MAC | RCC_AHBPeriph_ETH_MAC_Tx | RCC_AHBPeriph_ETH_MAC_Rx, ENABLE);
    /* 原厂 8 MHz HSE 经 /2 和 x15 得到 PHY 的 60 MHz，主 PLL 保持不变。 */
    RCC_PLL3Cmd(DISABLE);
    RCC_PREDIV2Config(RCC_PREDIV2_Div2);
    RCC_PLL3Config(RCC_PLL3Mul_15);
    RCC_PLL3Cmd(ENABLE);
    uint32_t limit = 100000u;
    while (RCC_GetFlagStatus(RCC_FLAG_PLL3RDY) == RESET)
        if (!--limit)
            return 0;

    EXTEN->EXTEN_CTR |= EXTEN_ETH_10M_EN;
    if (!wch_eth_configure_mac(mac))
        return 0;
    phy.revision = DBGMCU_GetCHIPID() & 0xf0;
    phy.random = (mac[3] ^ mac[4] ^ mac[5]) * 214017u + 2531017u;
    return reset_phy();
}

/** @brief 按原厂顺序切换收发线对或 P/N 极性，并用两次 BCR 写入重启自协商。 */
static int restart(uint16_t mdix)
{
    if (!ETH_WritePHYRegister(PHY_ADDR, PHY_MDIX, mdix))
        return 0;
    uint16_t control;
    if (!wch_eth_phy_read(PHY_ADDR, PHY_BCR, &control) ||
        !ETH_WritePHYRegister(PHY_ADDR, PHY_BCR, (control & ~1u) | PHY_Restart_AutoNegotiation))
        return 0;
    return wch_eth_phy_read(PHY_ADDR, PHY_BCR, &control) &&
           ETH_WritePHYRegister(PHY_ADDR, PHY_BCR, control | TR_MASK | PHY_Restart_AutoNegotiation);
}

/** @brief 先判定线对，再切换极性。尝试次数和随机探测间隔来自原厂 LinkProcess。 */
static int negotiate(uint16_t partner, uint16_t status)
{
    int signal = (partner & SELECTOR) != 0;
    /* 对端刚发出协商脉冲时加速线对检测，其他阶段维持原厂间隔。 */
    if (!(signal && phy.tr < 2) && wch_ticks - phy.since < phy.delay)
        return 1;
    uint16_t mdix;
    if (!wch_eth_phy_read(PHY_ADDR, PHY_MDIX, &mdix))
        return 0;
    phy.since = wch_ticks;
    phy.delay = POLL_MS;
    if ((signal && !phy.tr) || (!signal && phy.tr == 1))
    {
        if (++phy.attempts == 8)
        {
            phy.tr = phy.attempts = 0;
            return ETH_WritePHYRegister(PHY_ADDR, PHY_MDIX, PN_AUTO);
        }
        if (phy.tr)
            phy.random = phy.random * 214017u + 2531017u;
        phy.tr = 1;
        phy.delay = POLL_MS + phy.random % 100;
        return restart((mdix & ~TR_MASK) | ((mdix & 1u) ? 2u : 1u));
    }
    if (signal)
    {
        /* 找到对端后先试正常极性，连续 6 次协商未完成再反转。 */
        phy.tr = 2;
        phy.absent = 0;
        if (phy.polarity == PN_AUTO)
            phy.polarity = PN_NORMAL;
        else if (!phy.pending)
        {
            phy.pending = 1;
            phy.attempts = 0;
            return 1;
        }
        else if (++phy.attempts >= 6 && !(status & PHY_AutoNego_Complete))
        {
            phy.attempts = 0;
            phy.polarity ^= PN_REVERSE;
        }
        else
            return 1;
    }
    /* 无协商信号时依次回退到反相、自动检测，持续 5 s 无信号则复位。 */
    else if (phy.polarity == PN_AUTO)
        return ++phy.absent <= 5000 / POLL_MS || reset_phy();
    else if (++phy.absent < ((!phy.pending && phy.polarity == PN_NORMAL) ? 5 : 16))
        return 1;
    else if (!phy.pending && phy.polarity == PN_NORMAL)
    {
        phy.absent = 0;
        phy.polarity = PN_REVERSE;
    }
    else
    {
        phy.tr = phy.pending = phy.absent = phy.attempts = 0;
        phy.polarity = PN_AUTO;
        return restart(PN_AUTO);
    }
    return restart((mdix & ~PN_MASK) | phy.polarity);
}

/** @brief 从协商结果设置 MAC 双工模式，打开原厂极性检测窗口。 */
static int link_up(uint16_t partner)
{
    uint32_t mode = ETH_Mode_HalfDuplex;
    phy.parallel = !partner && phy.revision == 0x20;
    if (phy.parallel)
    {
        if (!ETH_WritePHYRegister(PHY_ADDR, PHY_MDIX, phy.reversed ? PN_REVERSE : PN_NORMAL))
            return -1;
    }
    else if (partner)
    {
        uint16_t status;
        if (!wch_eth_phy_read(PHY_ADDR, PHY_STATUS, &status))
            return -1;
        phy.reversed = 0;
        if ((status & 4u) || (partner & SELECTOR) != 1u)
            mode = ETH_Mode_FullDuplex;
    }
    ETH->MACCR = (ETH->MACCR & ~(ETH_Speed_100M | ETH_Speed_1000M | ETH_Mode_FullDuplex)) | mode;
    ETH->MACFFR |= ETH_ReceiveAll_Enable | ETH_PromiscuousMode_Enable;
    ETH->MMCCR |= ETH_MMCCR_CR;
    phy.linked = phy.detecting = 1;
    phy.since = wch_ticks;
    return 1;
}

int wch_eth_link(void)
{
    uint32_t elapsed = wch_ticks - phy.since;
    uint16_t status;
    if (!wch_eth_phy_read(PHY_ADDR, PHY_BSR, &status))
        return -1;
    if (!phy.linked)
    {
        uint16_t partner;
        if (!wch_eth_phy_read(PHY_ADDR, PHY_ANLPAR, &partner))
            return -1;
        if ((status & PHY_Linked_Status) && (status & PHY_AutoNego_Complete))
            return link_up(partner);
        return negotiate(partner, status) ? 0 : -1;
    }
    if (!(status & PHY_Linked_Status))
    {
        if (phy.parallel && elapsed < 100)
            phy.reversed ^= 1u;
        phy.linked = 0;
        return 0;
    }
    /* 0x20 版 FIFO 溢出须重置 MAC；描述符所有权交给 NetX 驱动统一恢复。 */
    if (phy.revision == 0x20 && (ETH->DMAMFBOCR & (ETH_DMAMFBOCR_OFOC | ETH_DMAMFBOCR_MFA)))
        return -1;
    if (phy.detecting && elapsed >= 2 * POLL_MS)
    {
        /* 直连固定速率设备时，只在首次连通的前 100 ms 检测快速断开。 */
        phy.parallel = 0;
        phy.since = wch_ticks;
        if (ETH->MMCRGUFCR)
        {
            ETH->MACFFR &= ~(ETH_ReceiveAll_Enable | ETH_PromiscuousMode_Enable);
            phy.detecting = 0;
        }
        else if (ETH->MMCRFCECR >= 3)
        {
            uint16_t mdix;
            if (!wch_eth_phy_read(PHY_ADDR, PHY_MDIX, &mdix))
                return -1;
            mdix = (mdix & PN_REVERSE) ? (mdix & ~PN_MASK) : (mdix | PN_REVERSE);
            if (!ETH_WritePHYRegister(PHY_ADDR, PHY_MDIX, mdix))
                return -1;
            ETH->MMCCR |= ETH_MMCCR_CR;
        }
    }
    return 1;
}
