/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbfs.c
 * @brief CH585M-R1 评估板 P1 全速设备口，PB10 为 D−，PB11 为 D+。
 */
#if defined(WCH_USBX_CH585) && defined(WCH_USBX_FS)
#include "ux_dcd_wch_usbfs.h"
#include "wch_device.h"
#include "wch_fault.h"
#include "CH58x_common.h"

/** @brief 复用启动阶段开启的外部晶振和 PLL，先接通引脚，EP0 就绪后由设备控制器上拉。 */
void wch_usbfs_clock_init(void)
{
    _Static_assert(USB_IRQn == 22, "CH585 USBFS IRQ");
    _Static_assert(WCH_CLOCK_SOURCE == CLK_SOURCE_HSE_PLL_78MHz, "CH585 USBFS requires HSE PLL");
    PFIC_DisableIRQ(USB_IRQn);
    PFIC_SetPriority(USB_IRQn, 0);

    const uint16_t mask = RB_CLK_SYS_MOD | RB_CLK_PLL_DIV | RB_OSC32M_SEL;
    if ((R16_CLK_SYS_CFG & mask) != (WCH_CLOCK_SOURCE & mask))
        wch_panic_detail(WCH_FAULT_CLOCK, R16_CLK_SYS_CFG);

    /* 不强制上拉。SIE 恢复时清除 RB_UC_DEV_PU_EN 就能让主机看到断开。 */
    R16_PIN_CONFIG = (R16_PIN_CONFIG & ~RB_UDP_PU_EN) | RB_PIN_USB_EN;
}
#endif
