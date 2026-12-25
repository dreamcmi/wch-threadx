/**
 * SPDX-License-Identifier: Apache-2.0
 * @file context.S
 * @brief 青稞 RV32E 的上下文切换。中断和首次调度用完整帧，主动切换可用 ILP32E 短帧。
 */
#include "frame.h"

    .section .text.wch_context,"ax",@progbits
    .align 2
    /* 异步入口的 t0 已由 WCH_THREADX_IRQ 保存，sp 由帧地址恢复。 */
    .macro save_body
    .irp n,1,3,4,6,7,8,9,10,11,12,13,14,15
    sw x\n, WCH_INT_BASE+4*\n(sp)
    .endr
    .endm

    .macro saved_registers op
    \op gp, WCH_INT_BASE+12(sp)
    \op tp, WCH_INT_BASE+16(sp)
    \op s0, WCH_CALL_S0(sp)
    \op s1, WCH_CALL_S0+4(sp)
    .endm

    /** @brief 首次启动没有旧线程，切至独立中断栈后再进 C 调度器。 */
    .global _tx_thread_schedule
_tx_thread_schedule:
    csrci mstatus, 8
    li a0, 0
    j .Ldispatch

    /** @brief 保存调用前的 MIE 到 MPIE。返回地址来自 ra，允许在关中断状态下让出。 */
    .global _tx_thread_system_return
_tx_thread_system_return:
    addi sp, sp, -WCH_CALL_SIZE
#ifndef WCH_FAST_SWITCH
    sw t0, WCH_T0(sp)
#endif
    csrrci t0, mstatus, 8
    sw ra, WCH_EPC(sp)
#ifdef WCH_FAST_SWITCH
    saved_registers sw
    li t1, 1
    sw t1, WCH_CALL_FRAME(sp)
#else
    save_body
    sw zero, WCH_CALL_FRAME(sp)
#endif
    andi t0, t0, 8
    slli t0, t0, 4
    li t1, WCH_BASE_STATUS
    or t0, t0, t1
    sw t0, WCH_STATUS(sp)
    mv a0, sp
.Ldispatch:
    la t0, _tx_thread_system_stack_ptr
    lw sp, 0(t0)
    call wch_dispatch
    j .Lrestore

    /** @brief 外设中断已关 MIE。先保存全部寄存器，再把回调和现场传给公共调度器。 */
    .align 2
    .global wch_irq_entry
wch_irq_entry:
    sw t0, WCH_ISR(sp)
    sw zero, WCH_CALL_FRAME(sp)
    csrr t0, mstatus
    sw t0, WCH_STATUS(sp)
    csrr t0, mepc
    sw t0, WCH_EPC(sp)
    save_body
    mv a0, sp
    lw a1, WCH_ISR(sp)
    la t0, _tx_thread_system_state
    lw t0, 0(t0)
    bnez t0, 1f
    la t0, _tx_thread_system_stack_ptr
    lw sp, 0(t0)
1:
    call wch_irq_dispatch

    /* 从目标线程的帧判断恢复路径。mret 前禁止打开中断，避免打断半恢复的现场。 */
.Lrestore:
    mv sp, a0
    lw t0, WCH_EPC(sp)
    csrw mepc, t0
    lw t0, WCH_STATUS(sp)
    csrw mstatus, t0
#ifdef WCH_FAST_SWITCH
    lw t0, WCH_CALL_FRAME(sp)
    bnez t0, .Lshort
#endif
    .irp n,1,3,4,5,6,7,8,9,10,11,12,13,14,15
    lw x\n, WCH_INT_BASE+4*\n(sp)
    .endr
    addi sp, sp, WCH_FRAME_SIZE
    .global wch_context_mret
wch_context_mret:
    mret
#ifdef WCH_FAST_SWITCH
.Lshort:
    saved_registers lw
    lw ra, WCH_EPC(sp)
    addi sp, sp, WCH_CALL_SIZE
    j wch_context_mret
#endif
