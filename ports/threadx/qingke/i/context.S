/**
 * SPDX-License-Identifier: Apache-2.0
 * @file context.S
 * @brief 青稞 RV32I 的上下文切换。整数版使用 32 个通用寄存器，单精度版另存浮点现场。
 * @details 异步中断保留目标指令集的全部线程现场。主动调用按 ABI 裁剪。
 *          调用 C 前切换到系统栈，所有路径保持栈 16 字节对齐。
 */
#include "frame.h"
#ifdef WCH_USER_MODE
#include "wch_irq.h"
#ifdef WCH_ECALL_TIMING
#include "ecall_timing.h"
#endif
    /* 受保护的线程栈从低地址到高地址依次为 U 帧、扩展槽和 M 入口帧。 */
#define WCH_M_FRAME (WCH_FRAME_SIZE + 16)
    .macro trusted_registers
    lw gp, WCH_M_FRAME+WCH_INT_BASE+12(sp)
    lw tp, WCH_M_FRAME+WCH_INT_BASE+16(sp)
#ifndef WCH_INTEGER_ONLY
    fscsr zero
#endif
    .endm
#ifdef WCH_FAST_ECALL
    /** @brief 只有同步 ECALL 可以利用 C 调用约定。s0..s11 和 fs0..fs11 由被调用方保护。
     *  @details t0、gp、tp 和用户 a3 在第一次 mret 前已保存。a3 暂存 mtval。
     *           这些指令都在可抢占的 M 线程里执行，异步中断另外压入完整现场。
     */
    .macro ecall_registers integer, floating
    .irp n,1,6,7,10,11,12,14,15,16,17,28,29,30,31
    \integer x\n, WCH_INT_BASE+4*\n(sp)
    .endr
#ifndef WCH_INTEGER_ONLY
    .irp n,0,1,2,3,4,5,6,7,10,11,12,13,14,15,16,17,28,29,30,31
    \floating f\n, WCH_FP+4*\n(sp)
    .endr
#endif
    .endm
#endif
#endif
    .section .text.wch_context,"ax",@progbits
    .align 2

    /* t0 在读取 mstatus 之前单独保存。 */
    .macro save_body
    .irp n,1,3,4,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    sw x\n, WCH_INT_BASE+4*\n(sp)
    .endr
#ifndef WCH_INTEGER_ONLY
    frcsr t0
    sw t0, WCH_FCSR(sp)
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    fsw f\n, WCH_FP+4*\n(sp)
    .endr
#endif
    .endm

#ifdef WCH_FAST_SWITCH
    /** @brief 主动切换跨越普通 C 调用边界，ra 从 mepc 副本恢复。
     *  整数模式保留 gp、tp 和 s0..s11，仅测量包装额外需要 t0、t1。
     *  单精度模式沿用原帧布局，额外保留 fs0..fs11 和 fcsr。
     */
    .macro call_registers integer, floating
#ifdef WCH_INTEGER_ONLY
    \integer gp, WCH_INT_BASE+12(sp)
    \integer tp, WCH_INT_BASE+16(sp)
#ifdef WCH_PROFILE
    \integer t1, WCH_INT_BASE+24(sp)
#endif
    \integer s0, WCH_CALL_S0(sp)
    \integer s1, WCH_CALL_S0+4(sp)
    .irp n,18,19,20,21,22,23,24,25,26,27
    \integer x\n, WCH_CALL_S0+8+4*(\n-18)(sp)
    .endr
#else
    .irp n,3,4,6,8,9,18,19,20,21,22,23,24,25,26,27
    \integer x\n, 4*\n(sp)
    .endr
    .irp n,8,9,18,19,20,21,22,23,24,25,26,27
    \floating f\n, WCH_FP+4*\n(sp)
    .endr
#endif
    .endm
#endif

    /** @brief 初次调度。此时仍在启动栈，不需要保存调用者。 */
    .global _tx_thread_schedule
_tx_thread_schedule:
    csrci mstatus, 8
    li a0, 0
    j .Ldispatch

    /** @brief 主动阻塞或让出。用调用者 ra 和进入前的 MIE 构造 mret 帧。 */
#ifdef WCH_PROFILE
    .global wch_raw_return
wch_raw_return:
#else
    .global _tx_thread_system_return
_tx_thread_system_return:
#endif
    addi sp, sp, -WCH_CALL_SIZE
#if !defined(WCH_INTEGER_ONLY) || !defined(WCH_FAST_SWITCH) || defined(WCH_PROFILE)
    sw t0, WCH_T0(sp)
#endif
    csrrci t0, mstatus, 8
#ifdef WCH_FAST_SWITCH
    sw ra, WCH_EPC(sp)
    call_registers sw, fsw
#ifndef WCH_INTEGER_ONLY
    frcsr t1
    sw t1, WCH_FCSR(sp)
#endif
    li t1, 1
    sw t1, WCH_CALL_FRAME(sp)
#else
    sw t0, WCH_STATUS(sp)
    sw ra, WCH_EPC(sp)
    save_body
    lw t0, WCH_STATUS(sp)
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

    /** @brief 向量入口已分配栈帧并保存 t0。统一处理全部外设的现场和调度。 */
    .global wch_irq_entry
    .align 2
wch_irq_entry:
    sw t0, WCH_ISR(sp)
#ifdef WCH_FAST_SWITCH
    /* 线程栈会复用。每次异步进入都显式清除上一次主动调用留下的标记。 */
    sw zero, WCH_CALL_FRAME(sp)
#endif
    csrr t0, mstatus
    sw t0, WCH_STATUS(sp)
    csrr t0, mepc
    sw t0, WCH_EPC(sp)
    save_body
#ifdef WCH_USER_MODE
    lw t0, WCH_STATUS(sp)
    srli t0, t0, 11
    andi t0, t0, 3
    bnez t0, .Lirq_machine
    trusted_registers
    /* 越界用户栈交给线程故障出口，不能带着损坏的 sp 返回。 */
    lw t0, WCH_FRAME_SIZE(sp)
    andi a0, t0, 15
    bnez a0, .Lbad_stack
    lw a0, WCH_FRAME_SIZE+4(sp)
    bltu t0, a0, .Lbad_stack
    lw a0, WCH_FRAME_SIZE+8(sp)
    bltu a0, t0, .Lbad_stack
.Lirq_machine:
#endif
    mv a0, sp
    lw a1, WCH_ISR(sp)
    la t0, _tx_thread_system_state
    lw t0, 0(t0)
    bnez t0, 1f
    la t0, _tx_thread_system_stack_ptr
    lw sp, 0(t0)
1:
    call wch_irq_dispatch

    /** @brief 恢复选中的上下文。写 mstatus 时 MIE 仍关闭，由 mret 恢复 MPIE。 */
.Lrestore:
    mv sp, a0
    lw t0, WCH_EPC(sp)
    csrw mepc, t0
#ifndef WCH_INTEGER_ONLY
    lw t0, WCH_FCSR(sp)
    fscsr t0
#endif
#ifdef WCH_FAST_SWITCH
    /* 只看被选中的目标帧。主动切换可能恢复异步现场，反之亦然。 */
    lw t0, WCH_CALL_FRAME(sp)
    bnez t0, .Lrestore_call
#endif
#ifndef WCH_INTEGER_ONLY
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    flw f\n, WCH_FP+4*\n(sp)
    .endr
#endif
    lw t0, WCH_STATUS(sp)
#ifdef WCH_USER_MODE
    srli t0, t0, 11
    andi t0, t0, 3
    beqz t0, .Lrestore_user
    lw t0, WCH_STATUS(sp)
#endif
    csrw mstatus, t0
    .irp n,1,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    lw x\n, WCH_INT_BASE+4*\n(sp)
    .endr
.Lpop:
    addi sp, sp, WCH_FRAME_SIZE
    .global wch_context_mret
wch_context_mret:
    mret

#ifdef WCH_FAST_SWITCH
.Lrestore_call:
    call_registers lw, flw
    lw t0, WCH_STATUS(sp)
    csrw mstatus, t0
    lw ra, WCH_EPC(sp)
#if !defined(WCH_INTEGER_ONLY) || defined(WCH_PROFILE)
    lw t0, WCH_T0(sp)
#endif
#ifdef WCH_INTEGER_ONLY
    addi sp, sp, WCH_CALL_SIZE
    j wch_context_mret
#else
    j .Lpop
#endif
#endif

#ifdef WCH_USER_MODE
    /** @brief 由官方线程外壳在 M 态调用。保留入口现场，以便正常返回后走 TX_COMPLETED。 */
    .global wch_user_run
    .type wch_user_run, @function
    .align 2
wch_user_run:
    addi sp, sp, -WCH_FRAME_SIZE
    save_body
    sw ra, WCH_EPC(sp)
    sw zero, WCH_CALL_FRAME(sp)
    li t0, WCH_INITIAL_STATUS
    sw t0, WCH_STATUS(sp)
    addi sp, sp, -WCH_M_FRAME
    mv a1, a0
    mv a0, sp
    call wch_user_init
    csrci mstatus, 8
    mv a0, sp
    j .Lrestore

    /** @brief 只相信内核栈中的现场。每次返回 U 都重建 MPP、MPIE 和浮点使能。 */
.Lrestore_user:
    li t0, (WCH_INITIAL_STATUS & ~0x1800)
    csrw mstatus, t0
    addi t0, sp, WCH_FRAME_SIZE
    csrw mscratch, t0
    .irp n,1,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    lw x\n, WCH_INT_BASE+4*\n(sp)
    .endr
#ifdef WCH_ECALL_TIMING
    ecall_finish
#endif
    lw sp, WCH_FRAME_SIZE(sp)
    mret

    /** @brief 异常退出后才运行内核服务。阻塞期间 PFIC 不占用异常层级。 */
    .global Ecall_U_Mode_Handler
    .global HardFault_Handler
    .global Break_Point_Handler
    .align 2
Ecall_U_Mode_Handler:
HardFault_Handler:
Break_Point_Handler:
    wch_push_frame .Lmachine_fault
#ifdef WCH_ECALL_TIMING
    ecall_stamp WCH_VECTOR_TIME
#endif
    csrr t0, mstatus
    sw t0, WCH_STATUS(sp)
    srli t0, t0, 11
    andi t0, t0, 3
    bnez t0, .Lmachine_fault
    sw zero, WCH_CALL_FRAME(sp)
    csrr t0, mepc
    sw t0, WCH_EPC(sp)
#ifdef WCH_FAST_ECALL
    /* 入口与用户故障共用。只有来自 U 且 mcause 正好为 8 的同步请求可以走捷径。 */
    csrr t0, mcause
    addi t0, t0, -8
    beqz t0, .Lecall
#endif
    save_body
    trusted_registers
    csrr a2, mcause
    csrr a3, mtval
    j .Lservice
.Lbad_stack:
    li a2, -1
    mv a3, t0
.Lservice:
    mv a0, sp
    lw a1, WCH_M_FRAME+WCH_INT_BASE+40(sp)
    la t0, .Lservice_thread
    csrw mepc, t0
    li t0, WCH_INITIAL_STATUS
    csrw mstatus, t0
#ifdef WCH_ECALL_TIMING
    ecall_stamp WCH_ISR
#endif
    mret
.Lservice_thread:
    call wch_user_dispatch
    csrci mstatus, 8
#ifdef WCH_ECALL_TIMING
    ecall_stamp WCH_FRAME_SIZE+12
#endif
    beqz a0, .Lcontinue_user
    addi sp, sp, WCH_M_FRAME
.Lcontinue_user:
    mv a0, sp
    j .Lrestore

#ifdef WCH_FAST_ECALL
    /** @brief 先换好可信栈、gp、tp 和舍入环境，再用 mret 退出异常，允许 ThreadX 抢占。
     *  @details mscratch 已由 wch_push_frame 清零。此后若发生中断，会在当前 sp 下方
     *           新建完整 M 帧，既不覆盖 U 帧，也不把尚未保存完的 U 帧交给调度器。
     */
.Lecall:
    sw gp, WCH_INT_BASE+12(sp)
    sw tp, WCH_INT_BASE+16(sp)
    sw a3, WCH_INT_BASE+52(sp)
    csrr a3, mtval
    lw gp, WCH_M_FRAME+WCH_INT_BASE+12(sp)
    lw tp, WCH_M_FRAME+WCH_INT_BASE+16(sp)
#ifndef WCH_INTEGER_ONLY
    fscsr t0, zero
    sw t0, WCH_FCSR(sp)
#endif
    la t0, wch_ecall_save
    csrw mepc, t0
    li t0, WCH_INITIAL_STATUS
    csrw mstatus, t0
#ifdef WCH_ECALL_TIMING
    ecall_stamp WCH_ISR
#endif
    mret

    .global wch_ecall_save
wch_ecall_save:
    ecall_registers sw, fsw
    mv a0, sp
    lw a1, WCH_M_FRAME+WCH_INT_BASE+40(sp)
    li a2, 8
    call wch_user_dispatch

    /** @brief 正常返回时先恢复调用者寄存器。退出用户入口时仍恢复原来的 M 线程外壳。 */
    .global wch_ecall_restore
wch_ecall_restore:
    bnez a0, .Lecall_exit
    ecall_registers lw, flw
    lw a3, WCH_INT_BASE+52(sp)
    /* mepc 随时会被中断改写，必须等到关中断后才能提交最终的 U 返回现场。 */
    .global wch_ecall_commit
wch_ecall_commit:
    csrci mstatus, 8
#ifdef WCH_ECALL_TIMING
    ecall_stamp WCH_FRAME_SIZE+12
#endif
    lw t0, WCH_EPC(sp)
    csrw mepc, t0
#ifndef WCH_INTEGER_ONLY
    lw t0, WCH_FCSR(sp)
    fscsr t0
#endif
    li t0, (WCH_INITIAL_STATUS & ~0x1800)
    csrw mstatus, t0
    addi t0, sp, WCH_FRAME_SIZE
    csrw mscratch, t0
    lw gp, WCH_INT_BASE+12(sp)
    lw tp, WCH_INT_BASE+16(sp)
    lw t0, WCH_T0(sp)
#ifdef WCH_ECALL_TIMING
    ecall_finish
#endif
    lw sp, WCH_FRAME_SIZE(sp)
    mret
.Lecall_exit:
    csrci mstatus, 8
    addi sp, sp, WCH_M_FRAME
    j .Lcontinue_user
#endif

    /** @brief NMI 和内核故障不可恢复。即使用户栈已失效，也使用独立的启动栈诊断。 */
    .global NMI_Handler
    .global Ecall_M_Mode_Handler
    .align 2
NMI_Handler:
Ecall_M_Mode_Handler:
.Lmachine_fault:
    csrci mstatus, 8
    csrw mscratch, zero
    .option push
    .option norelax
    la gp, __global_pointer$
    la sp, _eusrstack
    .option pop
    li a0, 0xf0
    tail wch_panic
#endif
