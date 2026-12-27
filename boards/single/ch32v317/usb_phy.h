/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usb_phy.h
 * @brief V317 评估板共用的 USB PHY 参考时钟。
 */
#ifndef WCH_V317_USB_PHY_H
#define WCH_V317_USB_PHY_H

#include "ch32v30x_rcc.h"

/** @brief 按 CH32V307EVT-3.22 的 D8C 配置由高速 PHY 同时提供全速端口的 48 MHz。 */
static inline __attribute__((always_inline)) void wch_usb_phy_enable(void)
{
    _Static_assert(HSE_VALUE == 8000000u, "USB PHY requires 8 MHz HSE");
    RCC_USBCLK48MConfig(RCC_USBCLK48MCLKSource_USBPHY);
    RCC_USBHSPLLCLKConfig(RCC_HSBHSPLLCLKSource_HSE);
    RCC_USBHSConfig(RCC_USBPLL_Div2);
    RCC_USBHSPLLCKREFCLKConfig(RCC_USBHSPLLCKREFCLK_4M);
    RCC_USBHSPHYPLLALIVEcmd(ENABLE);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_USBHS, ENABLE);
}

#ifdef WCH_USBX_DUAL
/** @brief 两个设备的启动线程共用一次初始化，后启动的端口不再写 PLL。 */
void wch_usb_phy_init(void);
#else
#define wch_usb_phy_init wch_usb_phy_enable
#endif
#endif
