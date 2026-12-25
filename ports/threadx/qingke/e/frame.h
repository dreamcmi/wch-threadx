/**
 * SPDX-License-Identifier: Apache-2.0
 * @file frame.h
 * @brief 青稞 RV32E 的 ILP32E 栈帧。只使用 x0 到 x15，不访问高寄存器或浮点寄存器。
 */
#ifndef WCH_FRAME_E_H
#define WCH_FRAME_E_H

#if __riscv_xlen != 32 || !defined(__riscv_32e) || !defined(__riscv_abi_rve) ||                    \
    !defined(__riscv_float_abi_soft) || defined(__riscv_flen) || defined(__riscv_vector)
#error "QingKe V2 requires RV32E, soft float and ILP32E"
#endif
#if defined(WCH_USER_MODE) || defined(WCH_PMP)
#error "This port only supports machine mode"
#endif

#define WCH_PORT_ISA "RV32E"
#define WCH_BASE_STATUS 0x1800
#define WCH_INITIAL_STATUS (WCH_BASE_STATUS | 0x80)
#define WCH_CALL_FRAME 0
#define WCH_INT_BASE 4
#define WCH_EPC 4
#define WCH_STATUS 12
#define WCH_T0 24
#define WCH_CALL_S0 24
#define WCH_SAVED_S_COUNT 2
#define WCH_ISR 68
#define WCH_VECTOR_TIME 72
#define WCH_FRAME_SIZE 80
#ifdef WCH_FAST_SWITCH
#define WCH_CALL_SIZE 32
#else
#define WCH_CALL_SIZE WCH_FRAME_SIZE
#endif

#ifndef __ASSEMBLER__
#include <stdint.h>
/** @brief 中断或首次调度使用完整帧。主动切换短帧只保存返回地址、状态、gp、tp、s0 和 s1。 */
typedef struct wch_frame
{
    uint32_t call_frame;
    uint32_t x[16]; /**< x0 放 mepc，x2 放 mstatus。线程恢复时用帧地址还原 sp。 */
    uint32_t isr;
    uint32_t vector_time;
    uint32_t reserved;
} wch_frame;
#endif
#endif
