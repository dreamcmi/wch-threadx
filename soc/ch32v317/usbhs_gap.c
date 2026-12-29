/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbhs_gap.c
 * @brief CH32V317 用 TIM2 检测 USBHS EP1 OUT 整包之间的空闲间隔。
 */
#if defined(WCH_USBX_HS) && defined(WCH_USBHS_RX_GAP)
#include "wch_usbhs.h"
#ifdef WCH_USBHS_PINGPONG
#include "wch_device.h"
#include "wch_fault.h"
#include "ch32v30x_rcc.h"

#if WCH_TIM == 2
#error "CH32V317 USBHS reserves TIM2, select SysTick or TIM3 through TIM7 for ThreadX"
#endif

#define GAP_INPUT_HZ WCH_TIMER_HZ
#include "../common/usb_gap_tim2.h"

/** @brief 核对 APB1 分频并打开 TIM2 时钟。 */
static inline void gap_clock_enable(void)
{
    _Static_assert(TIM2_IRQn == 44, "V317 TIM2 IRQ");
    _Static_assert(WCH_TIMER_HZ % GAP_TIMER_HZ == 0, "inexact TIM2 prescaler");
    /* APB1 不分频时 TIM2 使用 PCLK1，二分频时使用 2 × PCLK1，两者均等于 HCLK。 */
    if (SystemCoreClock != WCH_TIMER_HZ || (RCC->CFGR0 & RCC_PPRE1) > RCC_PPRE1_DIV2)
        wch_panic_detail(WCH_FAULT_CLOCK, SystemCoreClock);

    NVIC_DisableIRQ(TIM2_IRQn);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM2, ENABLE);
}
#endif /* WCH_USBHS_PINGPONG */
#endif /* WCH_USBX_HS && WCH_USBHS_RX_GAP */
