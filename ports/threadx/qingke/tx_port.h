/**
 * SPDX-License-Identifier: Apache-2.0
 * @file tx_port.h
 * @brief 青稞 RV32I 和 RV32E 共用的 ThreadX 类型、版本和临界区接口。
 */
#ifndef TX_PORT_H
#define TX_PORT_H

#include "frame.h"

#if defined(WCH_NETX_BSD) && !defined(__ASSEMBLER__)
/** @brief NetX Duo BSD 为每个线程保存套接字错误码。内核、库和应用须共用控制块布局。 */
#define TX_THREAD_USER_EXTENSION INT bsd_errno;
#endif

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
#if defined(TX_ENABLE_EVENT_TRACE) && defined(WCH_TRACE_BYTES)
/** @brief 等内核初始化完对象表后、应用创建线程前，启动本核 TraceX 记录。 */
void wch_trace_init(void);
#define TX_PORT_SPECIFIC_POST_INITIALIZATION wch_trace_init();
#ifdef WCH_TRACE_TIMER
/** @brief 从本核节拍驱动读取 32 位时间戳，不改写计数器和中断标志。 */
ULONG wch_trace_timestamp(void);
#undef TX_TRACE_TIME_SOURCE
#define TX_TRACE_TIME_SOURCE wch_trace_timestamp()
#endif
#endif

#ifdef TX_THREAD_INIT
CHAR _tx_version_id[] = "Eclipse ThreadX 6.5.2.202603b - WCH QingKe " WCH_PORT_ISA "/GNU";
#else
extern CHAR _tx_version_id[];
#endif
#endif
#endif
