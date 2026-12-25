/**
 * SPDX-License-Identifier: Apache-2.0
 * @file vectors.S
 * @brief 强符号覆盖 EVT 弱入口。普通 IRQ 经统一入口，故障路径不依赖线程栈或中断栈。
 */
#include "wch_device.h"
#include "wch_irq.h"

    WCH_THREADX_IRQ WCH_IRQ_HANDLER, wch_tick_isr

    .section .text.HardFault_Handler,"ax",@progbits
    .align 2
    .global NMI_Handler
    .global HardFault_Handler
NMI_Handler:
HardFault_Handler:
    csrci mstatus, 8
    csrr t0, mepc
    la t1, wch_fault_mepc
    sw t0, 0(t1)
    csrr t0, mcause
    la t1, wch_fault_mcause
    sw t0, 0(t1)
    li t0, 0xef
    la t1, wch_fault
    sw t0, 0(t1)
1:
    j 1b
