/**
 * SPDX-License-Identifier: Apache-2.0
 * @file frame.h
 * @brief 青稞 RV32I 的整数与单精度栈帧。C 和汇编共用字节偏移。
 */
#ifndef WCH_FRAME_I_H
#define WCH_FRAME_I_H
/* @brief C、切换汇编以及独立外设向量都必须通过同一份 ABI 检查。 */
#if __riscv_xlen != 32 || defined(__riscv_32e) || defined(__riscv_abi_rve) ||                      \
    defined(__riscv_vector)
#error "This frame requires RV32 without E or vector state"
#endif
#ifdef WCH_INTEGER_ONLY
#if !defined(__riscv_float_abi_soft) || defined(__riscv_flen)
#error "QingKe integer port requires rv32imac or rv32imc / ilp32 without hardware FP"
#endif
#ifdef __riscv_atomic
#define WCH_PORT_ISA "RV32IMAC"
#else
#define WCH_PORT_ISA "RV32IMC"
#endif
/* @brief 类型标记放在两种整数帧首部。主动帧复用 x7 及之后的空间密排 s0..s11。 */
#define WCH_CALL_FRAME 0
#define WCH_INT_BASE 4
#define WCH_CALL_S0 32
#define WCH_SAVED_S_COUNT 12
#define WCH_ISR 132
#define WCH_VECTOR_TIME 136
#define WCH_FRAME_SIZE 144
#define WCH_BASE_STATUS 0x1800
#else
#if !defined(__riscv_float_abi_single) || __riscv_flen != 32
#error "QingKe F port requires rv32imafc / ilp32f"
#endif
#define WCH_PORT_ISA "RV32F"
#define WCH_INT_BASE 0
#define WCH_FP 128
#define WCH_FCSR 256
#define WCH_ISR 260
#define WCH_VECTOR_TIME 264
#define WCH_CALL_FRAME 268
#define WCH_FRAME_SIZE 272
#define WCH_BASE_STATUS 0x7800
#endif
#if defined(WCH_INTEGER_ONLY) && defined(WCH_FAST_SWITCH)
#define WCH_CALL_SIZE 80
#else
#define WCH_CALL_SIZE WCH_FRAME_SIZE
#endif
#define WCH_EPC WCH_INT_BASE
#define WCH_STATUS (WCH_INT_BASE + 8)
#define WCH_T0 (WCH_INT_BASE + 20)
#define WCH_INITIAL_STATUS (WCH_BASE_STATUS | 0x80)
#ifndef __ASSEMBLER__
#include <stdint.h>
/** @brief 端口完整栈帧。特权信息只保存在 M 栈，x2 位置借给 mstatus。 */
typedef struct wch_frame
{
#ifdef WCH_INTEGER_ONLY
    uint32_t call_frame; /**< 两种长度的整数帧从同一位置辨别类型。 */
#endif
    uint32_t x[32]; /**< x0、x2 位置分别保存 mepc 和 mstatus。 */
#ifndef WCH_INTEGER_ONLY
    uint32_t f[32]; /**< 单精度寄存器的位模式。 */
    uint32_t fcsr;
#endif
    uint32_t isr;         /**< 中断入口临时保存普通 C 回调，恢复时不使用。 */
    uint32_t vector_time; /**< 测量版的定时器入口计数。 */
#ifdef WCH_INTEGER_ONLY
    uint32_t reserved; /**< 使完整帧对齐到 16 字节。 */
#else
    uint32_t call_frame; /**< 仅主动切换的 ABI 帧置一。首次启动、空闲和异步中断均为零。 */
#endif
} wch_frame;
#endif
#endif
