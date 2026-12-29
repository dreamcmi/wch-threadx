/**
 * SPDX-License-Identifier: Apache-2.0
 * @file fault.S
 * @brief H4 纯 M 态和 V3F 引导镜像的不可恢复异常入口。
 */
    .section .text.HardFault_Handler,"ax",@progbits
    .align 2
    .global NMI_Handler
    .global HardFault_Handler
    .type NMI_Handler, @function
    .type HardFault_Handler, @function
    /* 先保留入口状态并关中断。a0、a1、a2 依次把 mepc、mcause、mstatus 传给 C。 */
NMI_Handler:
HardFault_Handler:
    csrrci a2, mstatus, 8
    csrr a0, mepc
    csrr a1, mcause
    /* 原 sp、gp 均可能失效。禁止链接器改用 gp 相对寻址，重建两者后才能访问内存。
       故障处理不会返回，可直接从本核启动栈顶重新用栈。 */
    .option push
    .option norelax
    la gp, __global_pointer$
    la sp, _eusrstack
    .option pop
    tail wch_h4_fault
    .size HardFault_Handler, .-HardFault_Handler
    .size NMI_Handler, .-NMI_Handler
