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
#if defined(WCH_USBX_CH585) || defined(WCH_USBX_CH592)
    /* CH585M 和 CH592F 的全速口共用 USB 向量。每个镜像只启用一个口和一条 TMR2 向量。 */
#ifdef WCH_USBX_FS
    WCH_THREADX_IRQ USB_IRQHandler, wch_usbfs_isr
    WCH_THREADX_IRQ TMR2_IRQHandler, wch_usbfs_gap_isr
#else
    WCH_THREADX_IRQ USB2_DEVICE_IRQHandler, wch_usbhs_isr
    WCH_THREADX_IRQ TMR2_IRQHandler, wch_hs_gap_isr
#endif
#elif defined(WCH_USBX) && !defined(WCH_USBX_FS)
#ifdef WCH_USBHS_RX_GAP
    /* EP1 空闲到期可唤醒读线程，必须经统一入口保存现场并在中断退出时调度。 */
    WCH_THREADX_IRQ TIM2_IRQHandler, wch_hs_gap_isr
#endif
#ifdef WCH_USBHS_FAST_IRQ
#if defined(__riscv_flen) || defined(WCH_USER_MODE) || defined(__riscv_32e)
#error "USBHS direct continuation requires RV32I integer-only machine mode"
#endif
    /* 预处理 USBHS 整包，末包仍须交给统一入口唤醒线程。纯 M 态可使用当前栈，
     * 依照 ILP32 保存 ra、t0-t6、a0-a7，保持栈 16 字节对齐。
     * 不改 gp、tp、mepc，不开嵌套，s0-s11 由普通 C 调用约定保护。 */
    .pushsection .text.USBHS_IRQHandler,"ax",@progbits
    .align 2
    .global USBHS_IRQHandler
    .type USBHS_IRQHandler, @function
USBHS_IRQHandler:
    csrci mstatus, 8
    addi sp, sp, -64
    sw ra, 0(sp)
    sw t0, 4(sp)
    sw t1, 8(sp)
    sw t2, 12(sp)
    .irp n,10,11,12,13,14,15,16,17
    sw x\n, (16+4*(\n-10))(sp)
    .endr
    .irp n,28,29,30,31
    sw x\n, (48+4*(\n-28))(sp)
    .endr
    call wch_usbhs_try_advance
    mv t0, a0
    .irp n,10,11,12,13,14,15,16,17
    lw x\n, (16+4*(\n-10))(sp)
    .endr
    .irp n,28,29,30,31
    lw x\n, (48+4*(\n-28))(sp)
    .endr
    lw t2, 12(sp)
    lw t1, 8(sp)
    lw ra, 0(sp)
    beqz t0, .Lusbhs_full
    lw t0, 4(sp)
    addi sp, sp, 64
    mret
.Lusbhs_full:
    /* 复位、控制、尾包和异常先还原现场，再由统一入口保存完整帧并调度。 */
    lw t0, 4(sp)
    addi sp, sp, 64
    j wch_usbhs_slow
    .size USBHS_IRQHandler, .-USBHS_IRQHandler
    .popsection
    WCH_THREADX_IRQ wch_usbhs_slow, wch_usbhs_isr
#else
    WCH_THREADX_IRQ USBHS_IRQHandler, wch_usbhs_isr
#endif
#elif defined(WCH_USBX_FS) || defined(WCH_USBX_DUAL)
    WCH_THREADX_IRQ USBFS_IRQHandler, wch_usbfs_isr
#endif
