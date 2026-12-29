/**
 * SPDX-License-Identifier: Apache-2.0
 * @file fault.S
 * @brief 单核纯 M 态不可恢复异常入口。记录现场后停机，不依赖线程栈或中断栈。
 */
#include "wch_fault.h"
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
    li t0, WCH_FAULT_HARDFAULT_M
    la t1, wch_fault
    sw t0, 0(t1)
1:
    j 1b
