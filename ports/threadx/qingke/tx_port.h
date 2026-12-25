/**
 * SPDX-License-Identifier: Apache-2.0
 * @file tx_port.h
 * @brief 青稞 RV32 整数与单精度端口。沿用 ThreadX 6.5.2.202603b 的公共类型与临界区接口。
 */
#ifndef TX_PORT_H
#define TX_PORT_H

#include "frame.h"
#include "tx_port_riscv32_common.h"

#if defined(WCH_SINGLE_CSR_RESTORE) && defined(TX_DISABLE_INLINE) && !defined(__ASSEMBLER__)
/** @brief 只按进入临界区时的 MIE 恢复中断，不写回整个 mstatus。
 *  @details 临界区内部即使改变过 MIE，两个分支都显式恢复原状态，并提供编译器屏障。
 */
#undef TX_RESTORE
#define TX_RESTORE                                                                                 \
    do                                                                                             \
    {                                                                                              \
        if (interrupt_save & 8u)                                                                   \
            __asm__ volatile("csrsi mstatus, 8" ::: "memory");                                     \
        else                                                                                       \
            __asm__ volatile("csrci mstatus, 8" ::: "memory");                                     \
    } while (0);
#endif

#ifndef __ASSEMBLER__
#ifdef TX_THREAD_INIT
#ifdef WCH_INTEGER_ONLY
CHAR _tx_version_id[] = "Eclipse ThreadX 6.5.2.202603b - WCH QingKe RV32IMAC/GNU";
#else
CHAR _tx_version_id[] = "Eclipse ThreadX 6.5.2.202603b - WCH QingKe RV32F/GNU";
#endif
#else
extern CHAR _tx_version_id[];
#endif
#endif
#endif
