/**
 * SPDX-License-Identifier: Apache-2.0
 * @file user_irq.h
 * @brief RV32I 混合态的中断和异常入栈。只由 wch_irq.h 在启用用户态时引入。
 */
#ifndef WCH_USER_IRQ_H
#define WCH_USER_IRQ_H
#if !defined(__ASSEMBLER__) || !defined(WCH_USER_MODE)
#error "Use wch_irq.h in M/U assembly"
#endif
#include "frame.h"

/** @brief M 态的 mscratch 为零，U 态的 mscratch 保存本线程的可信栈顶。
 *  @param fatal M 态异常的故障入口。普通中断不传这个参数。
 *  @details 交换前绝不往 sp 写数据。U 的 sp 只作为数值放入内核栈的扩展槽。
 */
/* clang-format off */
.macro wch_push_frame fatal
    csrci mstatus, 8
    csrrw sp, mscratch, sp
    beqz sp, .Lmachine\@
    addi sp, sp, -WCH_FRAME_SIZE
    sw t0, WCH_T0(sp)
    csrrw t0, mscratch, zero
    sw t0, WCH_FRAME_SIZE(sp)
    j .Lready\@
.Lmachine\@:
    .ifnb \fatal
    /* 内核异常可能就是栈损坏，只允许跳到独立故障栈。 */
    j \fatal
    .endif
    csrrw sp, mscratch, zero
    addi sp, sp, -WCH_FRAME_SIZE
    sw t0, WCH_T0(sp)
.Lready\@:
.endm
/* clang-format on */
#endif
