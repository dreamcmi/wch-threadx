/**
 * SPDX-License-Identifier: Apache-2.0
 * @file trace_clock.h
 * @brief 单核和双核自动重装节拍的 TraceX 时间戳，仅由本核 tick.c 引入。
 */
#ifndef WCH_TRACE_CLOCK_H
#define WCH_TRACE_CLOCK_H

#include "tx_initialize.h"
#include "tx_thread.h"

/** @brief 用已处理的整拍数和本拍计数还原时间，不清除任何中断标志。
 *  @return 初始化期间为 0，运行期间返回计数器时间的低 32 位，要求未积压超过一拍。
 */
ULONG wch_trace_timestamp(void)
{
    static UCHAR starting = TX_TRUE;
    const ULONG period = WCH_TRACE_HZ / TX_TIMER_TICKS_PER_SECOND;
    if (starting)
    {
        /* 初始化时一直关中断，单个到期标志无法区分多次重装，只保留事件顺序。 */
        if (TX_THREAD_GET_SYSTEM_STATE() >= TX_INITIALIZE_IN_PROGRESS)
            return 0;
        /* 首次开中断时若已有积压，清标志前仍可能重装。先固定在第一拍边界，
           等首拍交付后再使用拍内计数。同步后整拍数回绕不会再次触发此分支。 */
        if (!wch_ticks && WCH_TRACE_PENDING)
            return period;
        starting = TX_FALSE;
    }

    ULONG ticks, pending, count;
    do
    {
        ticks = wch_ticks;
        pending = WCH_TRACE_PENDING;
        count = (ULONG)WCH_TRACE_COUNT;
        /* 读数恰逢重装或节拍交付时重采。ISR 入口在清标志和递增 wch_ticks 之前，
           此时硬件已经进入下一拍，应把尚未交付的这一拍计入。 */
    } while (pending != WCH_TRACE_PENDING || ticks != wch_ticks);
    return (ticks + (pending != 0)) * period + count;
}
#endif
