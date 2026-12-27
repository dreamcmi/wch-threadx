/**
 * SPDX-License-Identifier: Apache-2.0
 * @file vectors.S
 * @brief 强符号覆盖 EVT 节拍弱向量，普通 IRQ 经由统一入口进入调度器。
 */
#include "wch_device.h"
#include "wch_irq.h"

    WCH_THREADX_IRQ WCH_IRQ_HANDLER, wch_tick_isr
#ifdef WCH_NETX
    WCH_THREADX_IRQ ETH_IRQHandler, wch_eth_isr
#endif
#ifdef WCH_USBX
    WCH_THREADX_IRQ USBHS_IRQHandler, wch_usbhs_isr
#endif
