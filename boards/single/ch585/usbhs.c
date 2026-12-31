/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbhs.c
 * @brief CH585、CH587 高速 USB 设备口的时钟检查和引脚复用，PB12 接 U2DM，PB13 接 U2DP。
 */
#if (defined(WCH_USBX_CH585) || defined(WCH_USBX_CH587)) && defined(WCH_USBX_HS)
#include "wch_usbhs.h"
#include "wch_device.h"
#include "wch_fault.h"
#include "CH58x_common.h"

/** @brief 按 CH585EVT-1.9 和 CH587EVT-1.3 的 SimulateCDC 启用 USB2 引脚。 */
void wch_usbhs_clock_init(void)
{
    _Static_assert(USB2_DEVICE_IRQn == 37, "CH58x USB2 device IRQ");
    PFIC_DisableIRQ(USB2_DEVICE_IRQn);
    /* USBHS 使用高优先级。CH585 启用空闲计时时，先于 TMR2 结算到达的 DONE。 */
    PFIC_SetPriority(USB2_DEVICE_IRQn, 0);

    /* wch_clock_init 已切换到外部 32 MHz 晶振和 PLL，内核运行后不能重新切换时基。 */
    const uint8_t enabled = RB_CLK_XT32M_PON | RB_CLK_PLL_PON;
    if ((R8_HFCK_PWR_CTRL & enabled) != enabled || !(R16_CLK_SYS_CFG & RB_OSC32M_SEL) ||
        GetSysClock() != WCH_TIMER_HZ)
        wch_panic_detail(WCH_FAULT_CLOCK, R16_CLK_SYS_CFG);
#if defined(WCH_USBX_CH587)
    /* CH587 的 highcode_init() 关闭了 USB2 控制器时钟，先恢复门控再启动 PHY。 */
    SYS_ClkCmd(CLK_USB2, ENABLE);
#endif
    /* USBHS PHY 还有独立的 PLL。按 EVT 的顺序先供时钟，再切换差分引脚。 */
    R8_USBHS_PLL_CTRL = USBHS_PLL_EN;
    R16_PIN_CONFIG |= RB_PIN_USB2_EN;
}
#endif
