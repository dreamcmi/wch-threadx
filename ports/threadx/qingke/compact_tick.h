/**
 * SPDX-License-Identifier: Apache-2.0
 * @file compact_tick.h
 * @brief 青稞端口共用的 C 节拍入口。RV32E 缺少上游节拍汇编需要的高寄存器。
 */
#ifndef WCH_COMPACT_TICK_H
#define WCH_COMPACT_TICK_H
#include "tx_thread.h"
#include "tx_timer.h"

/** @brief 对应 ThreadX 6.5.2 的单核 RISC-V 节拍入口，只在已关中断的定时器回调中调用。
 *  @details 只处理本节拍新到期的条件，不能重复消费上一次尚未清除的到期标志。
 *           非空槽交由上游处理。两者同时到期时，先唤醒定时器线程，再轮转时间片。
 */
static inline void advance_tick(void)
{
    ++_tx_timer_system_clock;
    UINT rotate = _tx_timer_time_slice && --_tx_timer_time_slice == 0;
    if (rotate)
        _tx_timer_expired_time_slice = TX_TRUE;

    TX_TIMER_INTERNAL **slot = _tx_timer_current_ptr;
    if (*slot)
    {
        _tx_timer_expired = TX_TRUE;
        _tx_timer_expiration_process();
    }
    else
    {
        ++slot;
        _tx_timer_current_ptr = slot == _tx_timer_list_end ? _tx_timer_list_start : slot;
    }
    if (rotate)
        _tx_thread_time_slice();
}
#endif
