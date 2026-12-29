/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbhs_gap.c
 * @brief CH32H417 P2 高速设备的批量 OUT 空闲计时，支持 V3F 或 V5F 单核。
 */
#if defined(WCH_USBX_H417) && defined(WCH_USBX_HS) && !(defined(Core_V3F) && Run_Core == 1)
#include "wch_usbhs.h"
#include "usb_gap_tim6.h"

#if !defined(Run_Core) || (defined(Core_V3F) && Run_Core != 0) ||                                  \
    (defined(Core_V5F) && Run_Core != 1)
#error "H417 USBHS requires a standalone application core"
#endif

/** @brief 计时中断与 USBHS 同优先级，由 V3F 引导阶段分配到同一核。 */
void wch_hs_gap_init(void)
{
    usb_gap_init(65536u, 0x80);
}

/** @brief 关中断后停止计时，丢弃尚未交付的到期事件。 */
void wch_hs_gap_stop(void)
{
    usb_gap_stop();
}

/** @brief 在关中断的收包路径中重新计时。调用前须发布当前请求。
 *  @param us 空闲时长，单位 µs。支持 2～65536，超出范围时停表。
 */
void wch_hs_gap_start(unsigned us)
{
    TIM6->CTLR1 = GAP_TIMER_MODE;
    if (us < 2u || us > 65536u)
    {
        TIM6->INTFR = 0;
        return;
    }
    /* UG 让计数器和预分频器同时归零，URS 限制只有溢出才请求中断。 */
    TIM6->ATRLR = us - 1u;
    TIM6->SWEVGR = TIM_UG;
    TIM6->INTFR = 0;
    TIM6->CTLR1 = GAP_TIMER_MODE | TIM_CEN;
}

/** @brief 经 ThreadX 统一入口处理 TIM6，仅在本次计时有效到期时通知设备驱动。 */
void wch_hs_gap_isr(void)
{
    if (usb_gap_elapsed())
        wch_hs_gap_elapsed();
}
#endif
