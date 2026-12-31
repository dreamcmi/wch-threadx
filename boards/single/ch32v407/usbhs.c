/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbhs.c
 * @brief CH32V407、CH32V467 的 USBHS1 或 USBHS2 设备时钟和中断。
 */
#if defined(WCH_USBX_V407) && defined(WCH_USBX_HS)
#include "wch_usbhs.h"
#include "wch_fault.h"
#include "ch32v4x7_rcc.h"

#ifdef WCH_USBX_HS2
#define USBHS_IRQn USBHS2_IRQn
#define RCC_HBPeriph_USBHS RCC_HBPeriph_USBHS2
#define RCC_UTMIcmd RCC_UTMI2cmd
#else
#define USBHS_IRQn USBHS1_IRQn
#define RCC_HBPeriph_USBHS RCC_HBPeriph_USBHS1
#define RCC_UTMIcmd RCC_UTMI1cmd
#endif

/** @brief 按 CH32V407EVT-1.52 的 SimulateCDC 配置共享 PLL，只开放所选控制器的时钟。 */
void wch_usbhs_clock_init(void)
{
    _Static_assert(USBHS1_IRQn == 83 && USBHS2_IRQn == 85, "V4x7 USBHS IRQ");
    _Static_assert(HSE_VALUE == 25000000u, "V4x7 USBHS requires a 25 MHz HSE");
    NVIC_DisableIRQ(USBHS_IRQn);
    NVIC_SetPriority(USBHS_IRQn, 0x80);
    if (!(RCC->CTLR & RCC_HSERDY))
        wch_panic_detail(WCH_FAULT_CLOCK, RCC->CTLR);

    /* USBHS1 和 USBHS2 共用 USBHS PLL。其他外设已启动它时不能复位。 */
    if (!(RCC->CTLR & RCC_USBHSPLLRDY))
    {
        RCC_HBPeriphClockCmd(RCC_HBPeriph_USBHS, DISABLE);
        RCC->CTLR &= ~RCC_USBHSPLLON;
        RCC_USBHSPLLCLKConfig(RCC_USBHSPLLCLKSource_HSE);
        RCC_USBHSPLLReferConfig(RCC_USBHSPLLCKREFCLK_25M);
        RCC->CTLR |= RCC_USBHSPLLON;
        for (UINT i = 0; i < 1000000u && !(RCC->CTLR & RCC_USBHSPLLRDY); ++i)
        {
        }
        if (!(RCC->CTLR & RCC_USBHSPLLRDY))
            wch_panic_detail(WCH_FAULT_CLOCK, RCC->CTLR);
    }
    RCC_UTMIcmd(ENABLE);
    RCC_HBPeriphClockCmd(RCC_HBPeriph_USBHS, ENABLE);
}
#endif
