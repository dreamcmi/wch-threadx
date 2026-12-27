/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbfs.c
 * @brief CH32V317WCU6 评估板 P6 全速端口，PA11 为 DM，PA12 为 DP。
 */
#if defined(WCH_USBX) && defined(WCH_USBX_FS)
#include "ux_dcd_wch_usbfs.h"
#include "usb_phy.h"

void wch_usbfs_clock_init(void)
{
    _Static_assert(USBFS_IRQn == 83, "USBFS IRQ");
    NVIC_DisableIRQ(USBFS_IRQn);
    wch_usb_phy_init();
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_USBFS, ENABLE);
    NVIC_SetPriority(USBFS_IRQn, 0x90);
}
#endif
