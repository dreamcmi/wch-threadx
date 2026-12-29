/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbhs.c
 * @brief CH32X315 用 TIM2 检测 USBHS EP1 OUT 收到整包后的空闲间隔。
 */
#if defined(WCH_USBX_X315) && defined(WCH_USBX_HS)
#include "ux_dcd_wch.h"
#include "wch_device.h"
#include "wch_fault.h"
#include "ch32x3x5_rcc.h"

#if WCH_TIM == 2
#error "CH32X315 USBHS reserves TIM2, select SysTick, TIM3 or TIM4 for ThreadX"
#endif

#define GAP_INPUT_HZ HCLKClock
#include "../usb_gap.h"

/** @brief 核对 HCLK 频率并打开 HB1 上的 TIM2 时钟。 */
static inline void gap_clock_enable(void)
{
    _Static_assert(TIM2_IRQn == 42, "X315 TIM2 IRQ");
    if (HCLKClock != WCH_TIMER_HZ || !HCLKClock || HCLKClock % GAP_TIMER_HZ)
        wch_panic_detail(WCH_FAULT_CLOCK, HCLKClock);

    NVIC_DisableIRQ(TIM2_IRQn);
    RCC_HB1PeriphClockCmd(RCC_HB1Periph_TIM2, ENABLE);
}
#endif
