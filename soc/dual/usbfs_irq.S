/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbfs_irq.S
 * @brief H417 V3F 的 USBFS 与 TIM6 向量。只有不涉及线程唤醒的续包可直接返回。
 */
#if defined(WCH_USBX_H417) && defined(WCH_USBX_FS)
#include "wch_irq.h"

    WCH_THREADX_IRQ TIM6_IRQHandler, wch_usbfs_gap_isr
#ifndef WCH_USBFS_FAST_IRQ
    WCH_THREADX_IRQ USBFS_IRQHandler, wch_usbfs_isr
#else
#if defined(WCH_USER_MODE) || defined(TX_ENABLE_EVENT_TRACE) || defined(__riscv_32e)
#error "USBFS fast IRQ requires RV32I machine mode without event trace"
#endif
    .pushsection .text.USBFS_IRQHandler,"ax",@progbits
    .align 2
    .global USBFS_IRQHandler
    .type USBFS_IRQHandler, @function
USBFS_IRQHandler:
    /* 与统一入口共用帧和 t0 槽。保持关中断，mepc 不变，在当前 M 栈调用普通
     * C 函数。它不得调用内核或修改中断状态。被调用者按 ABI 保护 s 和 fs 寄存器。 */
    wch_push_frame
    .irp n,1,6,7,10,11,12,13,14,15,16,17,28,29,30,31
    sw x\n, WCH_INT_BASE+4*\n(sp)
    .endr
#ifdef __riscv_flen
    /* 即使当前生成的续包代码只使用整数，也要保护硬浮点 ABI 允许改写的现场。 */
    frcsr t0
    sw t0, WCH_FCSR(sp)
    .irp n,0,1,2,3,4,5,6,7,10,11,12,13,14,15,16,17,28,29,30,31
    fsw f\n, WCH_FP+4*\n(sp)
    .endr
#endif
    call wch_usbfs_try_advance
    mv t0, a0
#ifdef __riscv_flen
    lw t1, WCH_FCSR(sp)
    fscsr t1
    .irp n,0,1,2,3,4,5,6,7,10,11,12,13,14,15,16,17,28,29,30,31
    flw f\n, WCH_FP+4*\n(sp)
    .endr
#endif
    .irp n,1,6,7,10,11,12,13,14,15,16,17,28,29,30,31
    lw x\n, WCH_INT_BASE+4*\n(sp)
    .endr
    beqz t0, .Lusbfs_slow
    lw t0, WCH_T0(sp)
    addi sp, sp, WCH_FRAME_SIZE
    mret
.Lusbfs_slow:
    /* 状态与 wch_push_frame 刚结束时一致。请求结束、控制和复位均可触发调度。 */
    la t0, wch_usbfs_isr
    j wch_irq_entry
    .size USBFS_IRQHandler, .-USBFS_IRQHandler
    .popsection
#endif
#endif
