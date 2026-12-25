/**
 * SPDX-License-Identifier: Apache-2.0
 * @file vectors.S
 * @brief 使用通用入口接管 CH32H417EVT-1.81 节拍（SysTick0/SysTick1 或 TIM2～TIM7）和软件中断向量。
 */
#include "timer_select.h"
#include "wch_irq.h"
    WCH_THREADX_IRQ WCH_TICK_HANDLER, wch_tick_isr
    WCH_THREADX_IRQ SW_Handler, wch_sw_isr
