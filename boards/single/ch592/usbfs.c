/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbfs.c
 * @brief CH592F 全速设备口，PB10 为 D−，PB11 为 D+。
 */
#if defined(WCH_USBX_CH592) && defined(WCH_USBX_FS)
#include "wch_usbfs.h"
#include "wch_device.h"
#include "wch_fault.h"
#include "CH59x_common.h"

/** @brief 核对 32 MHz 外部晶振和 PLL 的分频配置，启用 USB 模拟引脚。 */
void wch_usbfs_clock_init(void)
{
    _Static_assert(USB_IRQn == 22, "CH592 USBFS IRQ");
    _Static_assert(WCH_CLOCK_SOURCE == CLK_SOURCE_PLL_60MHz, "CH592 USBFS requires PLL");
    PFIC_DisableIRQ(USB_IRQn);
    PFIC_SetPriority(USB_IRQn, 0);

    const uint32_t clock = R32_CLK_SYS_CFG;
    if ((clock & (RB_CLK_SYS_MOD | RB_CLK_PLL_DIV)) != WCH_CLOCK_SOURCE)
        wch_panic_detail(WCH_FAULT_CLOCK, clock);

    /* 由 RB_UC_DEV_PU_EN 控制 D+ 上拉，EP0 就绪前和控制器复位期间保持断开。 */
    R16_PIN_ANALOG_IE = (R16_PIN_ANALOG_IE & ~RB_PIN_USB_DP_PU) | RB_PIN_USB_IE;
}
#endif
