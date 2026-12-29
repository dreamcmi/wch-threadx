/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usb_gap_tim6.h
 * @brief H417 USBFS 和 USBHS 共用的 TIM6 单次计时操作。每个镜像只启用一个设备口。
 */
#ifndef WCH_USB_GAP_TIM6_H
#define WCH_USB_GAP_TIM6_H

#include "timer_select.h"
#include "wch_fault.h"
#include "ch32h417.h"
#include "ch32h417_rcc.h"

#if WCH_TICK_TIM == 6
#error "H417 USBX reserves TIM6, select another ThreadX tick source"
#endif
#if defined(WCH_USBX_FS) && defined(WCH_USBX_HS)
#error "H417 USBFS and USBHS cannot share TIM6"
#endif

enum
{
    GAP_TIMER_HZ = 1000000u,
    GAP_TIMER_MODE = TIM_OPM | TIM_URS
};

/** @brief 在连接主机前初始化 1 MHz 单次计时，保持计数器停止。
 *  @param period_us 初始周期，单位 µs，范围为 2～65536。
 *  @param priority 分配给 TIM6 的中断优先级。
 */
static inline void usb_gap_init(unsigned period_us, uint8_t priority)
{
    _Static_assert(TIM6_IRQn == 100, "H417 TIM6 IRQ");
    if (!HCLKClock || HCLKClock % GAP_TIMER_HZ || HCLKClock / GAP_TIMER_HZ > 65536u)
        wch_panic_detail(WCH_FAULT_CLOCK, HCLKClock);
    NVIC_DisableIRQ(TIM6_IRQn);
#ifdef WCH_USBX_FS
    /* P1 在 V3F 应用线程中分配。P2 已由 V3F 在引导时分配给应用核。 */
    NVIC_SetAllocateIRQ(TIM6_IRQn, Core_ID_V3F);
#endif
    RCC_HB1PeriphClockCmd(RCC_HB1Periph_TIM6, ENABLE);
    TIM6->CTLR1 = GAP_TIMER_MODE;
    TIM6->DMAINTENR = 0;
    TIM6->PSC = HCLKClock / GAP_TIMER_HZ - 1u;
    TIM6->ATRLR = period_us - 1u;
    TIM6->SWEVGR = TIM_UG;
    TIM6->INTFR = 0;
    NVIC_ClearPendingIRQ(TIM6_IRQn);
    NVIC_SetPriority(TIM6_IRQn, priority);
    TIM6->DMAINTENR = TIM_UIE;
    NVIC_EnableIRQ(TIM6_IRQn);
}

/** @brief 在关中断的请求完成或撤销路径中停表，废弃尚未交付的到期事件。 */
static inline void usb_gap_stop(void)
{
    TIM6->CTLR1 = GAP_TIMER_MODE;
    TIM6->INTFR = 0;
}

/** @brief 在 TIM6 中断中读取并清除更新标志，忽略停表或重启前已挂起的旧中断。
 *  @return 本次计时已到期返回 1，否则返回 0。
 */
static inline unsigned usb_gap_elapsed(void)
{
    if (!(TIM6->INTFR & TIM_UIF))
        return 0;
    TIM6->INTFR = 0;
    return 1;
}
#endif
