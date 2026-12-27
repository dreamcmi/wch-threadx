/**
 * SPDX-License-Identifier: Apache-2.0
 * @file vectors.S
 * @brief 使用通用入口接管 CH32H417EVT-1.81 节拍向量（SysTick0/SysTick1 或 TIM2～TIM7）。
 */
#include "timer_select.h"
#include "wch_irq.h"
    WCH_THREADX_IRQ WCH_TICK_HANDLER, wch_tick_isr
#ifdef WCH_NETX
    WCH_THREADX_IRQ ETH_IRQHandler, wch_eth_isr
#endif
