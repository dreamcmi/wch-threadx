/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbhs.c
 * @brief CH32H417QEU6-R0 的 P2 高速设备时钟和调试引脚复用，依据 CH32H417EVT-1.81。
 */
#if defined(WCH_USBX_H417) && defined(WCH_USBX_HS) && !(defined(Core_V3F) && Run_Core == 1)
#include "ux_dcd_wch.h"
#include "wch_fault.h"
#include "ch32h417.h"
#include "ch32h417_gpio.h"
#include "ch32h417_rcc.h"

/** @brief 由应用核的 USBX 初始化线程调用一次，控制器驱动准备好端点后再开放中断。
 *  @warning P2 的 D+、D- 与 P3 的 SWCLK、SWDIO 共用 PB8、PB9，运行前须断开调试器。
 *  @details 调试等待窗口由应用提供。此处只限时等待 PLL 锁定，不占用 SysTick。
 */
void wch_usbhs_clock_init(void)
{
    _Static_assert(USBHS_IRQn == 56, "H417 USBHS IRQ");
    _Static_assert(HSE_VALUE == 25000000u, "H417 USBHS requires a 25 MHz HSE");
    NVIC_DisableIRQ(USBHS_IRQn);
    NVIC_SetPriority(USBHS_IRQn, 0x80);

    /* 按 SimulateCDC 的 USBHS_RCC_Init 配置。系统使用 USBHS PLL 时不能关断重配。 */
    if ((RCC->PLLCFGR & RCC_SYSPLL_SEL) != RCC_SYSPLL_USBHS)
    {
        if (!(RCC->CTLR & RCC_HSERDY))
            wch_panic_detail(WCH_FAULT_CLOCK, RCC->CTLR);
        RCC_USBHS_PLLCmd(DISABLE);
        RCC_USBHSPLLCLKConfig(RCC_USBHSPLLSource_HSE);
        RCC_USBHSPLLReferConfig(RCC_USBHSPLLRefer_25M);
        RCC_USBHSPLLClockSourceDivConfig(RCC_USBHSPLL_IN_Div1);
        RCC_USBHS_PLLCmd(ENABLE);
    }
    unsigned limit = 1000000u;
    while (!(RCC->CTLR & RCC_USBHS_PLLRDY))
        if (!--limit)
            wch_panic_detail(WCH_FAULT_CLOCK, RCC->CTLR);

    /* PLL 锁定后才释放调试引脚，确保时钟异常时仍保留调试入口。 */
    RCC_HB2PeriphClockCmd(RCC_HB2Periph_AFIO | RCC_HB2Periph_GPIOB, ENABLE);
    GPIO_PinRemapConfig(GPIO_Remap_SWJ_Disable, ENABLE);
    RCC_UTMIcmd(ENABLE);
    RCC_HBPeriphClockCmd(RCC_HBPeriph_USBHS, ENABLE);
}
#endif
