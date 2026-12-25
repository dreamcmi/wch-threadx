/**
 * SPDX-License-Identifier: Apache-2.0
 * @file wch_irq.h
 * @brief 青稞 RV32 外设中断静态绑定入口。仅供预处理汇编文件引用。
 * @details WCH_THREADX_IRQ USART2_IRQHandler, serial_rx_isr
 *          回调为普通 void serial_rx_isr(void)，由回调确认并清除中断源。
 *          禁止给回调加 interrupt 属性、等待资源或手动开启中断嵌套。
 */
#ifndef WCH_IRQ_H
#define WCH_IRQ_H
#ifndef __ASSEMBLER__
#error "Use WCH_THREADX_IRQ in a preprocessed .S file"
#endif
#include "frame.h"

/** @brief M 态的 mscratch 为零，U 态的 mscratch 保存本线程的可信栈顶。
 *  @details 交换前绝不往 sp 写数据。U 的 sp 只作为数值放入内核栈的扩展槽。
 */
.macro wch_push_frame fatal
    csrci mstatus, 8
#ifdef WCH_USER_MODE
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
#endif
    addi sp, sp, -WCH_FRAME_SIZE
    sw t0, WCH_T0(sp)
#ifdef WCH_USER_MODE
.Lready\@:
#endif
.endm

/** @brief 覆盖启动表的弱向量，先保护 t0，再用它传递回调地址。
 *  @details 测量时可传入计数器绝对地址或采样符号，二者均读取低 16 位。 */
.macro WCH_THREADX_IRQ vector, callback, counter=0, sample
    .pushsection .text.\vector,"ax",@progbits
    .align 2
    .global \vector
    .type \vector, @function
\vector:
    wch_push_frame
#ifdef WCH_USER_MODE
    /* 用户可能改过 gp，向量在恢复内核 gp 之前只能用 PC 相对寻址。 */
    .option push
    .option norelax
#endif
#ifdef WCH_PROFILE
    .ifnb \sample
    la t0, \sample
    lhu t0, 0(t0)
    sw t0, WCH_VECTOR_TIME(sp)
    .elseif \counter
    li t0, \counter
    lhu t0, 0(t0)
    sw t0, WCH_VECTOR_TIME(sp)
    .endif
#endif
    la t0, \callback
#ifdef WCH_USER_MODE
    .option pop
#endif
    j wch_irq_entry
    .size \vector, .-\vector
    .popsection
    .endm
#endif
