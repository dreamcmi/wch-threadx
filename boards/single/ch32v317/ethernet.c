/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ethernet.c
 * @brief 按 CH32V307EVT-3.22 的 eth_driver_CH32V317.c 管理片内 RMII 和 10/100M PHY。
 */
#include "ethernet.h"
#include "platform.h"
#include "ch32v30x_eth.h"
#include "ch32v30x_gpio.h"
#include "ch32v30x_rcc.h"

enum
{
    PHY_ADDR = 1,
    PAGE = 0x1f,
    SPEED_100 = 1u << 13,
    FULL_DUPLEX = 1u << 8
};

enum
{
    START,
    POWER_DOWN,
    WAIT_SIGNAL,
    NEGOTIATING
};

/* 驱动持有 IP 保护锁。跨轮询的时间用 1 kHz 节拍差值表示，允许计数器回卷。 */
static struct
{
    uint32_t query, power_since, pn_since;
    uint8_t phase, checking_pn, linked, invalid;
} phy;

/** @brief 仅用于 PLL 和 PHY 复位的最短等待，不改写 ThreadX 的 SysTick。
 *  @param us 等待微秒数，HCLK 为 96 MHz。每轮 32 个单周期指令，允许中断延长等待。
 */
static void wait_us(unsigned us)
{
    for (unsigned n = us * 3; n; --n)
        __asm__ volatile(".rept 32\n\tnop\n\t.endr" ::: "memory");
}

/** @brief 按原厂 RMII 映射配置 MDIO、MDC、收发信号和参考时钟。 */
static void rmii_init(void)
{
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOD | RCC_APB2Periph_GPIOE | RCC_APB2Periph_AFIO,
                           ENABLE);
    GPIO_ETH_MediaInterfaceConfig(GPIO_ETH_MediaInterface_RMII);
    GPIO_InitTypeDef pins = {GPIO_Pin_8, GPIO_Speed_50MHz, GPIO_Mode_AF_PP};
    GPIO_Init(GPIOD, &pins);
    pins.GPIO_Pin = GPIO_Pin_15 | GPIO_Pin_8 | GPIO_Pin_11 | GPIO_Pin_10 | GPIO_Pin_12;
    GPIO_Init(GPIOE, &pins);
    pins.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    pins.GPIO_Pin = GPIO_Pin_9 | GPIO_Pin_14 | GPIO_Pin_13;
    GPIO_Init(GPIOE, &pins);
}

/** @brief 对当前页的寄存器做读改写。总线无应答时禁止把全 1 写回 PHY。 */
static int update_phy(uint16_t reg, uint16_t clear, uint16_t set)
{
    uint16_t value;
    return wch_eth_phy_read(PHY_ADDR, reg, &value) &&
           ETH_WritePHYRegister(PHY_ADDR, reg, (value & ~clear) | set);
}

/** @brief 原厂 PHY_FuncInit 的中继模式和 RMII 收发时钟设置，成功后恢复第 0 页。 */
static int phy_configure(void)
{
    if (!ETH_WritePHYRegister(PHY_ADDR, PAGE, 0) || !update_phy(28, 0, 1u << 13) ||
        !ETH_WritePHYRegister(PHY_ADDR, PAGE, 7))
        return 0;
    return update_phy(16, 0xff0, 0x230) && ETH_WritePHYRegister(PHY_ADDR, PAGE, 0);
}

void wch_eth_stop(void)
{
    ETH_DeInit();
}

int wch_eth_init(const unsigned char mac[6])
{
    _Static_assert(HSE_VALUE == 8000000u, "V317 Ethernet requires 8 MHz HSE");
    RCC_AHBPeriphClockCmd(
        RCC_AHBPeriph_ETH_MAC | RCC_AHBPeriph_ETH_MAC_Tx | RCC_AHBPeriph_ETH_MAC_Rx, ENABLE);
    rmii_init();
    RCC_PLL3Cmd(DISABLE);
    RCC_PREDIV2Config(RCC_PREDIV2_Div1);
    RCC_PLL3Config(RCC_PLL3Mul_12_5);
    RCC_PLL3Cmd(ENABLE);
    unsigned limit = 1000;
    do
    {
        wait_us(10);
        if (!--limit)
            return 0;
    } while (RCC_GetFlagStatus(RCC_FLAG_PLL3RDY) == RESET);
    wait_us(300);
    /* 上次 MDIO 故障可能中断了切页操作，重新初始化时先选回基本页。 */
    if (!wch_eth_configure_mac(mac) || !ETH_WritePHYRegister(PHY_ADDR, PAGE, 0) ||
        !ETH_WritePHYRegister(PHY_ADDR, PHY_BCR, PHY_Reset))
        return 0;
    wait_us(1000);
    phy.query = wch_ticks;
    phy.phase = START;
    phy.checking_pn = phy.linked = phy.invalid = 0;
    return phy_configure();
}

/** @brief 按原厂 CheckPHYPN 的两次采样确认极性，必要时脉冲 0x16 位 5 并清中断。
 *  @param interval 自协商为 300 ms，强制 10M 为 200 ms。
 */
static int check_polarity(unsigned interval)
{
    if (phy.checking_pn && wch_ticks - phy.pn_since < interval)
        return 1;
    uint16_t status;
    if (!wch_eth_phy_read(PHY_ADDR, PHY_STATUS, &status))
        return 0;
    if (!(status & (1u << 12)))
        phy.checking_pn = 0;
    else if (!phy.checking_pn)
    {
        phy.checking_pn = 1;
        phy.pn_since = wch_ticks;
    }
    else
    {
        phy.checking_pn = 0;
        uint16_t aner = 0;
        if (interval != 200 && !wch_eth_phy_read(PHY_ADDR, PHY_ANER, &aner))
            return 0;
        if (!(aner & 1u))
        {
            if (!update_phy(0x16, 0, 1u << 5) || !update_phy(0x16, 1u << 5, 0))
                return 0;
            return wch_eth_phy_read(PHY_ADDR, 0x1e, &status);
        }
    }
    return 1;
}

/** @brief 将原厂 AccelerateLink 的掉电、唤醒和信号检测分散在多次轮询中。 */
static int accelerate_link(void)
{
    switch (phy.phase)
    {
    case START:
        if (!update_phy(0x18, 1u << 15, 0) || !update_phy(PHY_BCR, 0, PHY_Powerdown) ||
            !ETH_WritePHYRegister(PHY_ADDR, 0x13, 4))
            return 0;
        phy.power_since = wch_ticks;
        phy.phase = POWER_DOWN;
        break;
    case POWER_DOWN:
        if (wch_ticks - phy.power_since < 1220)
            break;
        if (!update_phy(0x18, 0, 1u << 15) || !update_phy(PHY_BCR, PHY_Powerdown, 0))
            return 0;
        wait_us(300);
        if (!phy_configure())
            return 0;
        phy.phase = WAIT_SIGNAL;
        break;
    case WAIT_SIGNAL:
    {
        if (!ETH_WritePHYRegister(PHY_ADDR, PAGE, 99))
            return 0;
        uint16_t status;
        if (!wch_eth_phy_read(PHY_ADDR, 0x19, &status) || !ETH_WritePHYRegister(PHY_ADDR, PAGE, 0))
            return 0;
        if ((status & 0xfu) == 2)
        {
            phy.phase = NEGOTIATING;
            return ETH_WritePHYRegister(PHY_ADDR, 0x13, 0);
        }
        break;
    }
    }
    return 1;
}

/** @brief 每秒检查基本状态，按实际协商结果设置 MAC。读失败时请求驱动复位。 */
static int query_link(uint16_t control)
{
    uint16_t status;
    if (!wch_eth_phy_read(PHY_ADDR, PHY_BSR, &status))
        return -1;
    if (!(status & PHY_Linked_Status))
        return 0;
    if ((control & PHY_AutoNegotiation) && !(status & PHY_AutoNego_Complete))
    {
        uint16_t partner;
        if (!wch_eth_phy_read(PHY_ADDR, PHY_ANLPAR, &partner))
            return -1;
        if (partner)
            return 0;
    }
    if (!phy.linked)
    {
        uint32_t mode = ETH->MACCR & ~(ETH_Speed_100M | ETH_Speed_1000M | ETH_Mode_FullDuplex);
        if (control & SPEED_100)
            mode |= ETH_Speed_100M;
        if (control & FULL_DUPLEX)
            mode |= ETH_Mode_FullDuplex;
        ETH->MACCR = mode;
        if (!ETH_WritePHYRegister(PHY_ADDR, 0x13, 0))
            return -1;
        phy.linked = 1;
    }
    return 1;
}

int wch_eth_link(void)
{
    uint16_t control;
    if (!wch_eth_phy_read(PHY_ADDR, PHY_BCR, &control))
        return -1;
    if (wch_ticks - phy.query >= 1000)
    {
        phy.query = wch_ticks;
        int link = query_link(control);
        if (link < 0 || phy.linked)
            return link;
    }
    if (!phy.linked)
    {
        if (control & PHY_AutoNegotiation)
            return check_polarity(300) && accelerate_link() ? 0 : -1;
        return (control & SPEED_100) || check_polarity(200) ? 0 : -1;
    }
    /* 原厂 CheckLinkValid 仅检查百兆，连续五次无有效信号则复位后恢复 BCR。 */
    uint16_t status;
    if ((control & SPEED_100) && !wch_eth_phy_read(PHY_ADDR, PHY_STATUS, &status))
        return -1;
    if (!(control & SPEED_100) || (status & (1u << 9)))
        phy.invalid = 0;
    else if (++phy.invalid == 5)
    {
        if (!ETH_WritePHYRegister(PHY_ADDR, PHY_BCR, PHY_Reset))
            return -1;
        wait_us(100);
        return ETH_WritePHYRegister(PHY_ADDR, PHY_BCR, control) ? 0 : -1;
    }
    return 1;
}
