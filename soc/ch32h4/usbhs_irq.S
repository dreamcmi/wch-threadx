/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbhs_irq.S
 * @brief H417 的 USBHS 和 TIM6 通过运行核的 ThreadX 统一入口保存现场并处理调度。
 */
#if defined(WCH_USBX_H417) && defined(WCH_USBX_HS) && !(defined(Core_V3F) && Run_Core == 1)
#include "wch_irq.h"

    WCH_THREADX_IRQ USBHS_IRQHandler, wch_usbhs_isr
    WCH_THREADX_IRQ TIM6_IRQHandler, wch_hs_gap_isr
#endif
