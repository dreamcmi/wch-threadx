/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ethernet.c
 * @brief 对照 CH32H417EVT-1.81 的 ETH/MAC_RAW/Common/ETH_Driver/eth_driver_100M.c
 *        管理 CH32H417QEU6 片内 10/100M PHY、指示灯与链路状态。
 */
#include "ethernet.h"
#include "platform.h"
#include "ch32h417_gpio.h"

enum
{
    PHY_ADDR = 1,
    PHY_PAGE_VALID = 99,
    PHY_REG_ESD = 0x14,
    PHY_REG_VALID = 0x1b,
    PHY_BCR_SPEED_100 = 1u << 13,
    PHY_STATUS_PN = 1u << 4,
    PHY_VALID_BIT = 1u << 2,
    PHY_LED_ENABLE = 1u << 9,
    MACPHYCR_PD = 1u << 30,
    MACPHYCR_RSTN = 1u << 31,
    TASK_MS = 20
};

/* 仅由 NetX 驱动在 IP 保护锁内串行访问。跨轮询时间基于 1 kHz wch_ticks，不改写 SysTick。 */
static struct
{
    uint32_t task_since, pn_since;
    uint8_t linked, checking_pn, valid, invalid, esd;
} phy;

/** @brief 仅用于 PHY 复位的短等待，不改写 ThreadX 的 SysTick。
 *  @param us 最少等待微秒数。V5F 为双发射核，按每轮至少 16 周期保守换算。
 */
static void wait_us(unsigned us)
{
    uint32_t mhz = SystemCoreClock / 1000000u;
    if (!mhz)
        mhz = 400u;
    for (uint32_t n = us * ((mhz + 15u) / 16u); n; --n)
        __asm__ volatile(".rept 32\n\tnop\n\t.endr" ::: "memory");
}

/** @brief 对当前页寄存器做读改写。MDIO 无应答时禁止写回无效数据。 */
static int update_phy(uint16_t reg, uint16_t clear, uint16_t set)
{
    uint16_t value;
    return wch_eth_phy_read(PHY_ADDR, reg, &value) &&
           ETH_WritePHYRegister(PHY_ADDR, reg, (value & ~clear) | set);
}

/** @brief 按原厂 eth_driver.h 的 PHY_PARA_CFG 在建链时写入内置 PHY 模拟参数。 */
static void phy_para_cfg(void)
{
    volatile uint32_t *reg = (volatile uint32_t *)0x4002a00cu;
    *reg = 0xfffffu;
    *reg = 0xfffffu;
    *reg = 0xfffffu;
    *reg = 0xc2000u;
}

/** @brief 按原厂 PHY_LEDCfg 配置 PF0(Link) 与 PF2(ACT) 指示灯，完成后恢复第 0 页。 */
static int phy_led_init(void)
{
    GPIO_InitTypeDef pin = {0};
    GPIO_PinAFConfig(GPIOF, GPIO_PinSource0, GPIO_AF10);
    GPIO_PinAFConfig(GPIOF, GPIO_PinSource2, GPIO_AF10);
    pin.GPIO_Speed = GPIO_Speed_Very_High;
    pin.GPIO_Mode = GPIO_Mode_AF_PP;
    pin.GPIO_Pin = GPIO_Pin_0 | GPIO_Pin_2;
    GPIO_Init(GPIOF, &pin);

    if (!ETH_WritePHYRegister(PHY_ADDR, PHY_PAG_SEL, PHY_REG_PAGE7))
        return 0;
    int ok = update_phy(PHY_INTERRUPT_MASK, 0, PHY_LED_ENABLE);
    return ETH_WritePHYRegister(PHY_ADDR, PHY_PAG_SEL, PHY_REG_PAGE0) && ok;
}

void wch_eth_stop(void)
{
    ETH_DeInit();
}

int wch_eth_init(const unsigned char mac[6])
{
    /* ETH PLL、ETH/GPIOF 时钟与 IRQ 核分配已在 V3F boot.c 中完成。 */
    ETH_DeInit();
    ETH->MACPHYCR &= ~MACPHYCR_PD;
    ETH->MACPHYCR |= MACPHYCR_RSTN;
    wait_us(100);

    if (!wch_eth_configure_mac(mac))
        return 0;
    if (!ETH_WritePHYRegister(PHY_ADDR, PHY_PAG_SEL, PHY_REG_PAGE0) ||
        !ETH_WritePHYRegister(PHY_ADDR, PHY_BCR, PHY_Reset))
        return 0;
    wait_us(1000);

    phy.task_since = wch_ticks;
    phy.linked = phy.checking_pn = phy.valid = phy.invalid = phy.esd = 0;
    return phy_led_init();
}

/** @brief 按原厂 WCHNET_CheckPHYPN 两次采样确认极性，必要时置位 CONTROL1 位 0。
 *  @param interval 自协商为 300 ms，强制 10M 为 200 ms。
 */
static int check_polarity(unsigned interval)
{
    if (phy.checking_pn && wch_ticks - phy.pn_since < interval)
        return 1;
    uint16_t status;
    if (!ETH_WritePHYRegister(PHY_ADDR, PHY_PAG_SEL, PHY_REG_PAGE0) ||
        !wch_eth_phy_read(PHY_ADDR, PHY_STATUS, &status))
        return 0;
    if (!(status & PHY_STATUS_PN))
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
        if (interval == 200 || !(aner & 1u))
            return update_phy(PHY_CONTROL1, 0, 1u);
    }
    return 1;
}

/** @brief 按原厂 ETH_LinkUpCfg 写入内置 PHY 参数，按 PHY_STATUS 设置 MAC 速率与双工。 */
static int link_up(void)
{
    phy_para_cfg();
    uint16_t status;
    if (!ETH_WritePHYRegister(PHY_ADDR, PHY_PAG_SEL, PHY_REG_PAGE0) ||
        !wch_eth_phy_read(PHY_ADDR, PHY_STATUS, &status))
        return -1;

    uint32_t mode = ETH->MACCR & ~(ETH_Speed_100M | ETH_Speed_1000M | ETH_Mode_FullDuplex);
    if (status & PHY_SPEED_100M_MODE)
        mode |= ETH_Speed_100M;
    if (status & PHY_FULL_DUPLEX_MODE)
        mode |= ETH_Mode_FullDuplex;
    ETH->MACCR = mode;

    phy.linked = 1;
    phy.checking_pn = phy.valid = phy.invalid = phy.esd = 0;
    phy.task_since = wch_ticks;
    return 1;
}

/** @brief 复位 PHY 并恢复原 BCR，返回 0 通知驱动停用 MAC 并重建描述符。 */
static int reset_phy_keep_bcr(uint16_t bcr)
{
    if (!ETH_WritePHYRegister(PHY_ADDR, PHY_PAG_SEL, PHY_REG_PAGE0) ||
        !ETH_WritePHYRegister(PHY_ADDR, PHY_BCR, PHY_Reset))
        return -1;
    wait_us(100);
    if (!ETH_WritePHYRegister(PHY_ADDR, PHY_BCR, bcr))
        return -1;
    phy.linked = phy.valid = phy.invalid = phy.esd = 0;
    return 0;
}

/** @brief 按原厂 WCHNET_CheckLinkVaild 检查百兆信号有效性，并始终恢复第 0 页。 */
static int check_link_valid(uint16_t bcr)
{
    if (phy.valid)
        return 1;
    if (!(bcr & PHY_BCR_SPEED_100))
    {
        phy.valid = 1;
        phy.invalid = 0;
        return 1;
    }
    if (!ETH_WritePHYRegister(PHY_ADDR, PHY_PAG_SEL, PHY_PAGE_VALID))
        return -1;
    uint16_t status;
    int read_ok = wch_eth_phy_read(PHY_ADDR, PHY_REG_VALID, &status);
    if (!ETH_WritePHYRegister(PHY_ADDR, PHY_PAG_SEL, PHY_REG_PAGE0) || !read_ok)
        return -1;
    if (status & PHY_VALID_BIT)
    {
        phy.invalid = 0;
        return 1;
    }
    if (++phy.invalid == 5)
        return reset_phy_keep_bcr(bcr);
    return 1;
}

/** @brief 按原厂 WCHNET_ESDExceptionHandling 检查 ESD 异常计数，连续 6 次异常则复位 PHY。 */
static int check_esd(uint16_t bcr)
{
    uint16_t value;
    if (!ETH_WritePHYRegister(PHY_ADDR, PHY_PAG_SEL, PHY_REG_PAGE0) ||
        !wch_eth_phy_read(PHY_ADDR, PHY_REG_ESD, &value))
        return -1;
    if (!value)
    {
        phy.esd = 0;
        return 1;
    }
    if (++phy.esd == 6)
        return reset_phy_keep_bcr(bcr);
    return 1;
}

int wch_eth_link(void)
{
    uint16_t bsr, bcr;
    if (!wch_eth_phy_read(PHY_ADDR, PHY_BSR, &bsr) || !wch_eth_phy_read(PHY_ADDR, PHY_BCR, &bcr))
        return -1;

    if (!phy.linked)
    {
        if (bsr & PHY_Linked_Status)
        {
            if (bcr & PHY_AutoNegotiation)
            {
                uint16_t partner;
                if (!wch_eth_phy_read(PHY_ADDR, PHY_ANLPAR, &partner))
                    return -1;
                if (!partner || (bsr & PHY_AutoNego_Complete))
                    return link_up();
            }
            else
                return link_up();
        }
        if (wch_ticks - phy.task_since >= TASK_MS)
        {
            phy.task_since = wch_ticks;
            if (bcr & PHY_AutoNegotiation)
                return check_polarity(300) ? 0 : -1;
            if (!(bcr & PHY_BCR_SPEED_100))
                return check_polarity(200) ? 0 : -1;
        }
        return 0;
    }

    if (!(bsr & PHY_Linked_Status))
    {
        phy.linked = 0;
        return 0;
    }

    if (wch_ticks - phy.task_since >= TASK_MS)
    {
        phy.task_since = wch_ticks;
        int ok = check_link_valid(bcr);
        if (ok <= 0)
            return ok;
        return check_esd(bcr);
    }
    return 1;
}
