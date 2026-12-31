/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbfs.c
 * @brief CH57x、CH58x 和 CH595 全速 USB 设备口的 PLL 检查、引脚和中断配置。
 */
#if defined(WCH_USBX_FS) &&                                                                        \
    (defined(WCH_USBX_CH572) || defined(WCH_USBX_CH573) || defined(WCH_USBX_CH581) ||              \
     defined(WCH_USBX_CH583) || defined(WCH_USBX_CH587) || defined(WCH_USBX_CH595))
#include "wch_usbfs.h"
#include "wch_device.h"
#include "wch_fault.h"
#include WCH_CHIP_HEADER

/** @brief 核对启动阶段选定的外部晶振和 PLL，不在 ThreadX 启动后切换系统时钟。 */
static void check_usb_clock(void)
{
#if defined(WCH_USBX_CH572)
    _Static_assert(WCH_CLOCK_SOURCE == CLK_SOURCE_HSE_PLL_100MHz, "CH572 USBFS PLL");
    const uint8_t clock = R8_CLK_SYS_CFG;
    const uint8_t mask = RB_CLK_SYS_MOD | RB_CLK_PLL_DIV;
#elif defined(WCH_USBX_CH573) || defined(WCH_USBX_CH583)
    _Static_assert(WCH_CLOCK_SOURCE == CLK_SOURCE_PLL_60MHz, "CH573/583 USBFS PLL");
    const uint16_t clock = R16_CLK_SYS_CFG;
    const uint16_t mask = RB_CLK_SYS_MOD | RB_CLK_PLL_DIV;
#else
#ifdef WCH_USBX_CH581
    _Static_assert(WCH_CLOCK_SOURCE == CLK_SOURCE_HSE_PLL_78MHz, "CH581 USBFS PLL");
#else
    _Static_assert(WCH_CLOCK_SOURCE == CLK_SOURCE_HSE_PLL_80MHz, "CH587/595 USBFS PLL");
#endif
    const uint16_t clock = R16_CLK_SYS_CFG;
    const uint16_t mask = RB_CLK_SYS_MOD | RB_CLK_PLL_DIV | RB_OSC32M_SEL;
#ifdef WCH_USBX_CH587
    /* 同一分频值也可来自 624 MHz PLL。此配置要求使用 480 MHz PLL。 */
    if (R8_PLL_CONFIG & RB_PLL_MODE)
        wch_panic_detail(WCH_FAULT_CLOCK, R8_PLL_CONFIG);
#endif
#endif
    if ((clock & mask) != (WCH_CLOCK_SOURCE & mask))
        wch_panic_detail(WCH_FAULT_CLOCK, clock);
}

/** @brief 接通全速控制器和模拟引脚。保持 D+ 无强制上拉，由驱动在 EP0 就绪后连接。 */
void wch_usbfs_clock_init(void)
{
#ifdef WCH_USBX_FS2
    _Static_assert(USB2_IRQn == 23, "CH582/583 USB2 IRQ");
    const IRQn_Type irq = USB2_IRQn;
#else
    _Static_assert(USB_IRQn == 22, "CH5xx USBFS IRQ");
    const IRQn_Type irq = USB_IRQn;
#endif
    PFIC_DisableIRQ(irq);
    PFIC_SetPriority(irq, 0);
    check_usb_clock();

#ifdef WCH_USBX_CH587
    /* CH587EVT-1.3 启动时关闭外设时钟，USB 和 USB2 使用不同的门控位。 */
    SYS_ClkCmd(CLK_USB, ENABLE);
#endif
#if defined(WCH_USBX_FS2)
    R16_PIN_ANALOG_IE = (R16_PIN_ANALOG_IE & ~RB_PIN_USB2_DP_PU) | RB_PIN_USB2_IE;
#elif defined(WCH_USBX_CH572)
    R16_PIN_ALTERNATE = (R16_PIN_ALTERNATE & ~RB_UDP_PU_EN) | RB_PIN_USB_EN;
#elif defined(WCH_USBX_CH581) || defined(WCH_USBX_CH587)
    R16_PIN_CONFIG = (R16_PIN_CONFIG & ~RB_UDP_PU_EN) | RB_PIN_USB_EN;
#else
    R16_PIN_ANALOG_IE = (R16_PIN_ANALOG_IE & ~RB_PIN_USB_DP_PU) | RB_PIN_USB_IE;
#endif
}
#endif
