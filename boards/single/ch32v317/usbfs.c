/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbfs.c
 * @brief CH32V30x 和 V317 全速设备口，PA11 为 DM，PA12 为 DP。
 */
#if defined(WCH_USBX) && defined(WCH_USBX_FS)
#include "wch_usbfs.h"
#include "ch32v30x_rcc.h"
#ifdef CH32V30x_D8C
#include "usb_phy.h"
#endif

void wch_usbfs_clock_init(void)
{
    _Static_assert(USBFS_IRQn == 83, "USBFS IRQ");
    NVIC_DisableIRQ(USBFS_IRQn);
#ifdef CH32V30x_D8
    /* V303 没有高速 PHY。按 CH32V307EVT-3.22 的 UAC 例程用 144 MHz PLL 三分频。 */
    _Static_assert(HSE_VALUE == 8000000u, "USBFS requires 8 MHz HSE");
    RCC_USBFSCLKConfig(RCC_USBFSCLKSource_PLLCLK_Div3);
#else
    wch_usb_phy_init();
#endif
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_USBFS, ENABLE);
    NVIC_SetPriority(USBFS_IRQn, 0x90);
}
#endif
