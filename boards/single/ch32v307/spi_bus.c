/**
 * SPDX-License-Identifier: Apache-2.0
 * @file spi_bus.c
 * @brief CH32V307RC 开发板的 SPI1 总线。短命令轮询，长数据由 DMA1 全双工搬运。
 */
#include "storage/spi_nor.h"
#include "ch32v30x.h"
#include "tx_api.h"
#include "storage_pins.h"

/* SPI1 默认映射，独占 DMA1 通道 2 (RX) / 3 (TX)。 */
#define NOR_SPI SPI1
#define CS_PIN (1u << WCH_SPI_CS_PIN)
#define RX_CHANNEL DMA1_Channel2
#define TX_CHANNEL DMA1_Channel3
#if WCH_SPI_DIVIDER != 2 && WCH_SPI_DIVIDER != 4
#error "WCH_SPI_DIVIDER must be 2 or 4"
#endif
_Static_assert(WCH_SPI_CS_PIN < 16, "invalid SPI chip select");
_Static_assert(WCH_SPI_SCK_PIN == 5 && WCH_SPI_MISO_PIN == 6 && WCH_SPI_MOSI_PIN == 7,
               "SPI1 requires its default mapping here");

enum
{
    DMA_MIN = 24,
    IO_LIMIT = 10000
};

/** @brief SPI1 使用 PCLK2，模式 3，8 位 MSB 优先。时钟变高时限制普通读取频率。 */
static int configure_bus(void)
{
    RCC->APB2PCENR |= WCH_SPI_GPIO_CLOCKS | RCC_AFIOEN | RCC_SPI1EN;
    RCC->AHBPCENR |= RCC_DMA1EN;
    if ((RX_CHANNEL->CFGR & DMA_CFGR2_EN) || (TX_CHANNEL->CFGR & DMA_CFGR3_EN))
        return 0;
    WCH_SPI_CS_PORT->BSHR = CS_PIN;
    RCC->APB2PRSTR |= RCC_SPI1RST;
    RCC->APB2PRSTR &= ~RCC_SPI1RST;
    AFIO->PCFR1 &= ~AFIO_PCFR1_SPI1_REMAP;
    /* 片选推挽，时钟和 MOSI 复用推挽，MISO 浮空输入，保留其余引脚。 */
    volatile uint32_t *cs = WCH_SPI_CS_PIN < 8 ? &WCH_SPI_CS_PORT->CFGLR : &WCH_SPI_CS_PORT->CFGHR;
    unsigned shift = 4u * (WCH_SPI_CS_PIN & 7u);
    *cs = (*cs & ~(15u << shift)) | (3u << shift);
    WCH_SPI_PORT->CFGLR = (WCH_SPI_PORT->CFGLR & 0x000fffffu) | (11u << (4u * WCH_SPI_SCK_PIN)) |
                          (4u << (4u * WCH_SPI_MISO_PIN)) | (11u << (4u * WCH_SPI_MOSI_PIN));
    uint16_t divider = (WCH_SPI_DIVIDER == 4 || SystemCoreClock > 96000000u) ? SPI_CTLR1_BR_0 : 0;
    NOR_SPI->CTLR1 =
        SPI_CTLR1_SSM | SPI_CTLR1_SSI | SPI_CTLR1_MSTR | SPI_CTLR1_CPOL | SPI_CTLR1_CPHA | divider;
    /* 96 MHz 下的二分频使用高速接收，四分频保持常规分频表。 */
    if (!divider && SystemCoreClock > 48000000u)
        NOR_SPI->HSCR = SPI_HSCR_HSRXEN;
    NOR_SPI->CTLR1 |= SPI_CTLR1_SPE;
    RX_CHANNEL->PADDR = (uintptr_t)&NOR_SPI->DATAR;
    TX_CHANNEL->PADDR = (uintptr_t)&NOR_SPI->DATAR;
    return 1;
}

/** @brief 设备内部擦写较长时让出 CPU，不更改 ThreadX 使用的 SysTick。 */
static int wait_ms(void)
{
    return tx_thread_sleep((TX_TIMER_TICKS_PER_SECOND + 999u) / 1000u) == TX_SUCCESS;
}

/** @brief 超时、溢出或主模式错误时终止命令。 */
static inline int wait_spi(uint16_t mask, uint16_t expected)
{
    for (unsigned i = 0; i < IO_LIMIT; ++i)
    {
        uint16_t status = NOR_SPI->STATR;
        if (status & (SPI_STATR_OVR | SPI_STATR_MODF))
            return 0;
        if ((status & mask) == expected)
            return 1;
    }
    return 0;
}

/** @brief 命令和短数据逐字节交换。读出当前字节后再发下一帧，允许中断抢占。 */
static int poll_bytes(const uint8_t *tx, uint8_t *rx, uint32_t bytes)
{
    for (uint32_t i = 0; i < bytes; ++i)
    {
        if (!wait_spi(SPI_STATR_TXE, SPI_STATR_TXE))
            return 0;
        NOR_SPI->DATAR = tx ? tx[i] : 0xff;
        if (!wait_spi(SPI_STATR_RXNE, SPI_STATR_RXNE))
            return 0;
        uint8_t value = (uint8_t)NOR_SPI->DATAR;
        if (rx)
            rx[i] = value;
    }
    return 1;
}

/** @brief 先配置接收再打开 SPI 请求。收、发均完成后才能交还调用方的缓冲区。 */
static int dma_bytes(const uint8_t *tx, uint8_t *rx, uint32_t bytes)
{
    uint8_t dummy = 0xff, discard;
    DMA1->INTFCR = DMA_CGIF2 | DMA_CGIF3;
    RX_CHANNEL->MADDR = (uintptr_t)(rx ? rx : &discard);
    TX_CHANNEL->MADDR = (uintptr_t)(tx ? tx : &dummy);
    RX_CHANNEL->CNTR = bytes;
    TX_CHANNEL->CNTR = bytes;
    /* CPU 对数据和描述寄存器的写入必须先于 DMA 启动。 */
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    RX_CHANNEL->CFGR = DMA_CFGR2_EN | DMA_CFGR2_PL | (rx ? DMA_CFGR2_MINC : 0);
    TX_CHANNEL->CFGR = DMA_CFGR3_EN | DMA_CFGR3_PL_1 | DMA_CFGR3_DIR | (tx ? DMA_CFGR3_MINC : 0);
    NOR_SPI->CTLR2 = SPI_CTLR2_RXDMAEN | SPI_CTLR2_TXDMAEN;

    int ok = 0;
    for (uint32_t limit = IO_LIMIT + 32u * bytes; limit; --limit)
    {
        uint32_t flags = DMA1->INTFR;
        if (flags & (DMA_TEIF2 | DMA_TEIF3))
            break;
        if ((flags & (DMA_TCIF2 | DMA_TCIF3)) == (DMA_TCIF2 | DMA_TCIF3))
        {
            ok = 1;
            break;
        }
    }
    NOR_SPI->CTLR2 = 0;
    TX_CHANNEL->CFGR = 0;
    RX_CHANNEL->CFGR = 0;
    DMA1->INTFCR = DMA_CGIF2 | DMA_CGIF3;
    /* 关闭外设请求及两路通道后再允许 CPU 读取或复用缓冲区。 */
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    return ok;
}

/** @brief 片选覆盖命令头和全部数据，长读按 DMA 的 16 位计数器分段。 */
static int transfer(const uint8_t *header, uint32_t header_bytes, const uint8_t *tx, uint8_t *rx,
                    uint32_t bytes)
{
    WCH_SPI_CS_PORT->BCR = CS_PIN;
    int ok = poll_bytes(header, NULL, header_bytes);
    while (ok && bytes)
    {
        uint32_t n = bytes > UINT16_MAX ? UINT16_MAX : bytes;
        ok = n >= DMA_MIN ? dma_bytes(tx, rx, n) : poll_bytes(tx, rx, n);
        if (tx)
            tx += n;
        if (rx)
            rx += n;
        bytes -= n;
    }
    ok = ok && wait_spi(SPI_STATR_BSY, 0);
    WCH_SPI_CS_PORT->BSHR = CS_PIN;
    return ok;
}

/** @brief 高频下短编程可在一拍内完成。低频下降低轮询次数，限制 CPU 忙等。 */
static unsigned program_polls(void)
{
    return SystemCoreClock >= 96000000u ? 256u : SystemCoreClock / 500000u;
}

const wch_spi_bus wch_board_spi_bus = {configure_bus, transfer, wait_ms, program_polls};
