/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbfs_gap.c
 * @brief CH32H417 的 USBFS 批量 OUT 包间隔计时，V3F 单核独占 TIM6。
 */
#if defined(WCH_USBX_H417) && defined(WCH_USBX_FS)
#include "wch_usbfs.h"
#include "usb_gap_tim6.h"

#if !defined(Core_V3F) || !defined(Run_Core) || Run_Core != 0
#error "H417 USBFS requires V3F standalone mode"
#endif

/** @brief 由 USBX 初始化线程在连接主机前设置 1 MHz 单次计时，保持计数器停止。 */
void wch_usbfs_gap_init(void)
{
    /* 让已完成的 USBFS 事务优先于到期处理。 */
    usb_gap_init(155u, 0xA0);
}

/** @brief 在关中断的请求撤销或完成路径中停止计时，废弃尚未处理的到期事件。 */
void wch_usbfs_gap_stop(void)
{
    usb_gap_stop();
}

/** @brief 在关中断的收包路径中先停计数，再清计数值和旧标志，重新计时 155 µs。 */
void wch_usbfs_gap_restart(void)
{
    TIM6->CTLR1 = GAP_TIMER_MODE;
    TIM6->CNT = 0;
    TIM6->INTFR = 0;
    TIM6->CTLR1 = GAP_TIMER_MODE | TIM_CEN;
}

/** @brief 在 TIM6 中断中检查并清除更新标志，忽略停表或重启前已挂起的旧中断。
 *  @return 本次计时已到期返回 1，否则返回 0。
 */
UINT wch_usbfs_gap_elapsed(void)
{
    return usb_gap_elapsed();
}
#endif
