/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbhs.c
 * @brief CH32V317WCU6 片内高速 PHY，使用 P4 的 PB6 (DM) 和 PB7 (DP)。
 */
/* 旧 MRS3 网络工程链接整个板级目录，未启用 USBX 时不能引入其头文件。 */
#ifdef WCH_USBX
#include "ux_dcd_wch.h"
#include "ch32v30x_rcc.h"

void wch_usbhs_clock_init(void)
{
    _Static_assert(HSE_VALUE == 8000000u, "USBHS requires 8 MHz HSE");
    _Static_assert(USBHS_IRQn == 85, "USBHS IRQ");
    NVIC_DisableIRQ(USBHS_IRQn);
    /* CH32V307EVT-3.22 USBHS/DEVICE，PHY 独立使用 HSE 二分频后的 4 MHz 参考。 */
    RCC_USBCLK48MConfig(RCC_USBCLK48MCLKSource_USBPHY);
    RCC_USBHSPLLCLKConfig(RCC_HSBHSPLLCLKSource_HSE);
    RCC_USBHSConfig(RCC_USBPLL_Div2);
    RCC_USBHSPLLCKREFCLKConfig(RCC_USBHSPLLCKREFCLK_4M);
    RCC_USBHSPHYPLLALIVEcmd(ENABLE);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_USBHS, ENABLE);
    NVIC_SetPriority(USBHS_IRQn, 0x80);
}
#endif /* WCH_USBX */
