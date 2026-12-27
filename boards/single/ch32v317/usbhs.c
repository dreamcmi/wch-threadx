/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbhs.c
 * @brief CH32V317WCU6 片内高速 PHY，使用 P4 的 PB6 (DM) 和 PB7 (DP)。
 */
/* 旧 MRS3 网络工程链接整个板级目录，未启用 USBX 时不能引入其头文件。 */
#if defined(WCH_USBX) && !defined(WCH_USBX_FS)
#include "ux_dcd_wch.h"
#include "usb_phy.h"

#ifdef WCH_USBX_DUAL
void wch_usb_phy_init(void)
{
    static UINT initialized;
    /* 防止在设置参考分频和使能 PLL 之间换到另一端口的初始化线程。 */
    TX_INTERRUPT_SAVE_AREA
    TX_DISABLE
    if (!initialized)
    {
        wch_usb_phy_enable();
        initialized = 1;
    }
    TX_RESTORE
}
#endif

void wch_usbhs_clock_init(void)
{
    _Static_assert(USBHS_IRQn == 85, "USBHS IRQ");
    NVIC_DisableIRQ(USBHS_IRQn);
    wch_usb_phy_init();
    NVIC_SetPriority(USBHS_IRQn, 0x80);
}
#endif /* WCH_USBX */
