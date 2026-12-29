/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbhs.c
 * @brief CH32X315MCU6 评估板 P1 的 USBHS 时钟和中断，DM 接 PD6，DP 接 PD7。
 */
#if defined(WCH_USBX_X315) && defined(WCH_USBX_HS)
#include "ux_dcd_wch.h"
#include "wch_fault.h"
#include "ch32x3x5_rcc.h"

/** @brief 按 CH32X315EVT-1.22 的 SimulateCDC 启用 UTMI，端点就绪后由驱动开放中断。 */
void wch_usbhs_clock_init(void)
{
    _Static_assert(USBHS_IRQn == 55, "X315 USBHS IRQ");
    _Static_assert(HSE_VALUE == 20000000u, "X315 USBHS requires a 20 MHz HSE");
    NVIC_DisableIRQ(USBHS_IRQn);
    NVIC_SetPriority(USBHS_IRQn, 0x80);

    /* SystemInit 已用 USBHS PLL 的 480 MHz 二分频作为系统时钟，不能在这里重启 PLL。 */
    const uint32_t ready = RCC_HSERDY | RCC_USBHSPLLRDY;
    if ((RCC->CTLR & ready) != ready)
        wch_panic_detail(WCH_FAULT_CLOCK, RCC->CTLR);
    RCC_UTMICmd(ENABLE);
    RCC_HBPeriphClockCmd(RCC_HBPeriph_USBHS, ENABLE);
}
#endif
