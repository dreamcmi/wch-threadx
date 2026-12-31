/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbhs.c
 * @brief CH32V205 高速 USB 设备口的时钟和中断，PB7 接 DM，PB6 接 DP。
 */
#if defined(WCH_USBX_V205) && defined(WCH_USBX_HS)
#include "wch_usbhs.h"
#include "wch_fault.h"
#include "ch32v205_rcc.h"

/** @brief 按 CH32V205EVT-1.52 的 SimulateCDC 启动独立 USBHS PLL，保持系统 PLL 不变。 */
void wch_usbhs_clock_init(void)
{
    _Static_assert(USBHS_IRQn == 69, "V205 USBHS IRQ");
    _Static_assert(HSE_VALUE == 8000000u, "V205 USBHS requires an 8 MHz HSE");
    NVIC_DisableIRQ(USBHS_IRQn);
    NVIC_SetPriority(USBHS_IRQn, 0x80);
    if (!(RCC->CTLR & RCC_HSERDY))
        wch_panic_detail(WCH_FAULT_CLOCK, RCC->CTLR);

    RCC_HBPeriphClockCmd(RCC_HBPeriph_USBHS, DISABLE);
    RCC_USBHS_PLLCmd(DISABLE);
    RCC_USBHSPLLCLKConfig(RCC_USBHSPLLSource_HSE);
    RCC_USBHSPLLReferConfig(RCC_USBHSPLLRefer_8M);
    RCC_USBHSPLLClockSourceDivConfig(RCC_USBHSPLL_IN_Div1);
    RCC_USBHS_PLLCmd(ENABLE);
    /* ThreadX 已接管时基。等待锁定时不调用原厂 SysTick 延时函数。 */
    for (UINT i = 0; i < 1000000u && !(RCC->CTLR & RCC_USBHS_PLLRDY); ++i)
    {
    }
    if (!(RCC->CTLR & RCC_USBHS_PLLRDY))
        wch_panic_detail(WCH_FAULT_CLOCK, RCC->CTLR);
    RCC_HBPeriphClockCmd(RCC_HBPeriph_USBHS, ENABLE);
}
#endif
