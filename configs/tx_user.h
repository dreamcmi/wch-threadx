/**
 * SPDX-License-Identifier: Apache-2.0
 * @file tx_user.h
 * @brief ThreadX 共用 1 ms 节拍和栈检查，按芯片的 SRAM 容量分配栈空间。
 */
#ifndef WCH_TX_USER_H
#define WCH_TX_USER_H

#if defined(WCH_SOC_CH32H4) == defined(WCH_RAM_KB)
#error "Define exactly one of WCH_SOC_CH32H4 and WCH_RAM_KB"
#endif

#define TX_TIMER_TICKS_PER_SECOND 1000UL
#define TX_ENABLE_STACK_CHECKING

#if defined(WCH_SOC_CH32H4)
/* V3F 和 V5F 各有独立的定时器线程，中断栈和空闲栈由各核单独分配。 */
#define TX_TIMER_THREAD_STACK_SIZE 2048
#elif WCH_RAM_KB == 2
#define WCH_IRQ_STACK_BYTES 384
#define WCH_IDLE_STACK_BYTES 96
#define TX_MINIMUM_STACK 384
#define TX_TIMER_PROCESS_IN_ISR
#elif WCH_RAM_KB <= 8
#define WCH_IRQ_STACK_BYTES 640
#define WCH_IDLE_STACK_BYTES 128
#define TX_MINIMUM_STACK 512
#define TX_TIMER_PROCESS_IN_ISR
#else
#if WCH_RAM_KB <= 10
#define WCH_IRQ_STACK_BYTES 1024
#else
#define WCH_IRQ_STACK_BYTES 1536
#endif
#define WCH_IDLE_STACK_BYTES 384
#ifndef TX_TIMER_PROCESS_IN_ISR
#define TX_TIMER_THREAD_STACK_SIZE 1280
#endif
#endif

#endif
