/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbhs.c
 * @brief CH565W、CH569W 高速 USB 设备口的时钟、电源检查和中断优先级设置。
 */
#if defined(WCH_USBX_CH569) && defined(WCH_USBX_HS)
#include "wch_usbhs.h"
#include "wch_device.h"
#include "wch_fault.h"
#include "CH56x_common.h"

/** @brief 30 MHz 外部晶振驱动 PHY。USBHS 使用其 60 MHz 输出，系统保持原有 PLL 分频。 */
void wch_usbhs_clock_init(void)
{
    _Static_assert(USBHS_IRQn == 25, "CH56x USBHS IRQ");
    PFIC_DisableIRQ(USBHS_IRQn);
    PFIC_SetPriority(USBHS_IRQn, 0);

    /* CH569DS1 第 3 章。复位后 USBHS 已供电、供时钟，不重新配置正在给内核供时的 PLL。 */
    if (!(R8_CLK_CFG_CTRL & RB_CLK_SEL_PLL) || GetSysClock() != WCH_TIMER_HZ ||
        (R8_SLP_CLK_OFF1 & RB_SLP_CLK_USBHS) || (R8_SLP_POWER_CTRL & RB_SLP_USBHS_PWRDN))
        wch_panic_detail(WCH_FAULT_CLOCK, R8_CLK_CFG_CTRL);
}
#endif
