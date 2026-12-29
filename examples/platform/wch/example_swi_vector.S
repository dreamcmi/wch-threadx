/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example_swi_vector.S
 * @brief 将青稞软件中断（SW_Handler，IRQ 14）接入 ThreadX 统一中断入口，供 ISR 示例使用。
 */
#include "wch_irq.h"

    WCH_THREADX_IRQ SW_Handler, example_platform_swi_isr
