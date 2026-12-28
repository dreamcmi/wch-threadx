/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbfs.c
 * @brief CH32H417 的 USBFS 批量 OUT 包间隔计时，V3F 单核独占 TIM6。
 */
#if defined(WCH_USBX_H417) && defined(WCH_USBX_FS)
#include "ux_dcd_wch_usbfs.h"
#include "timer_select.h"
#include "wch_fault.h"
#include "ch32h417.h"
#include "ch32h417_rcc.h"

#if !defined(Core_V3F) || !defined(Run_Core) || Run_Core != 0
#error "H417 USBFS requires V3F standalone mode"
#endif
#if WCH_TICK_TIM == 6
#error "H417 USBFS reserves TIM6, select another ThreadX tick source"
#endif

enum
{
    GAP_TIMER_HZ = 1000000u,
    GAP_US = 155u
};

/** @brief 由 USBX 初始化线程在连接主机前设置 1 MHz 单次计时，保持计数器停止。 */
void wch_usbfs_gap_init(void)
{
    _Static_assert(TIM6_IRQn == 100, "H417 TIM6 IRQ");
    if (!HCLKClock || HCLKClock % GAP_TIMER_HZ || HCLKClock / GAP_TIMER_HZ > 65536u)
        wch_panic_detail(WCH_FAULT_CLOCK, HCLKClock);
    NVIC_DisableIRQ(TIM6_IRQn);
    NVIC_SetAllocateIRQ(TIM6_IRQn, Core_ID_V3F);
    RCC_HB1PeriphClockCmd(RCC_HB1Periph_TIM6, ENABLE);
    TIM6->CTLR1 = TIM_OPM | TIM_URS;
    TIM6->DMAINTENR = 0;
    TIM6->PSC = HCLKClock / GAP_TIMER_HZ - 1u;
    TIM6->ATRLR = GAP_US - 1u;
    TIM6->SWEVGR = TIM_UG;
    TIM6->INTFR = 0;
    NVIC_ClearPendingIRQ(TIM6_IRQn);
    /* 让已完成的 USBFS 事务优先于到期处理。 */
    NVIC_SetPriority(TIM6_IRQn, 0xA0);
    TIM6->DMAINTENR = TIM_UIE;
    NVIC_EnableIRQ(TIM6_IRQn);
}

/** @brief 在关中断的请求撤销或完成路径中停止计时，废弃尚未处理的到期事件。 */
void wch_usbfs_gap_stop(void)
{
    TIM6->CTLR1 = TIM_OPM | TIM_URS;
    TIM6->INTFR = 0;
}

/** @brief 在关中断的收包路径中先停计数，再清计数值和旧标志，重新计时 155 µs。 */
void wch_usbfs_gap_restart(void)
{
    TIM6->CTLR1 = TIM_OPM | TIM_URS;
    TIM6->CNT = 0;
    TIM6->INTFR = 0;
    TIM6->CTLR1 = TIM_OPM | TIM_URS | TIM_CEN;
}

/** @brief 在 TIM6 中断中检查并清除更新标志，忽略停表或重启前已挂起的旧中断。
 *  @return 本次计时已到期返回 1，否则返回 0。
 */
UINT wch_usbfs_gap_elapsed(void)
{
    if (!(TIM6->INTFR & TIM_UIF))
        return 0;
    TIM6->INTFR = 0;
    return 1;
}
#endif
