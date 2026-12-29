/**
 * SPDX-License-Identifier: Apache-2.0
 * @file tx_example_common.h
 * @brief ThreadX 内核示例共享常量、栈容量适配与线程状态字符串辅助。
 */
#ifndef TX_EXAMPLE_COMMON_H
#define TX_EXAMPLE_COMMON_H

#include "example_common.h"

/* 按目标芯片 RAM 自动选择合理的线程栈大小，兼顾 2 KiB 小芯片与常规 32~448 KiB MCU。 */
#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 4)
#define TX_EX_STACK_SMALL TX_MINIMUM_STACK
#define TX_EX_STACK_MEDIUM TX_MINIMUM_STACK
#define TX_EX_STACK_LARGE TX_MINIMUM_STACK
#elif defined(WCH_RAM_KB) && (WCH_RAM_KB <= 16)
#define TX_EX_STACK_SMALL 512u
#define TX_EX_STACK_MEDIUM 768u
#define TX_EX_STACK_LARGE 1024u
#else
#define TX_EX_STACK_SMALL 1024u
#define TX_EX_STACK_MEDIUM 1536u
#define TX_EX_STACK_LARGE 2048u
#endif

/** @brief 统一定义常用教学优先级（ThreadX 数值越小优先级越高）。 */
enum
{
    TX_EX_PRIO_HIGHEST = 4u,
    TX_EX_PRIO_HIGH = 6u,
    TX_EX_PRIO_MEDIUM = 10u,
    TX_EX_PRIO_LOW = 14u,
    TX_EX_PRIO_LOWEST = 18u
};

/** @brief 将 ThreadX 线程状态枚举转换为中文/英文可读标签。
 *  @param state tx_thread_info_get() 返回的线程状态值。
 *  @return 静态常量字符串。
 */
static inline const char *tx_example_thread_state_str(UINT state)
{
    switch (state)
    {
    case TX_READY:
        return "READY";
    case TX_COMPLETED:
        return "COMPLETED";
    case TX_TERMINATED:
        return "TERMINATED";
    case TX_SUSPENDED:
        return "SUSPENDED";
    case TX_SLEEP:
        return "SLEEP";
    case TX_QUEUE_SUSP:
        return "QUEUE_SUSP";
    case TX_SEMAPHORE_SUSP:
        return "SEMAPHORE_SUSP";
    case TX_EVENT_FLAG:
        return "EVENT_FLAG";
    case TX_BLOCK_MEMORY:
        return "BLOCK_MEMORY";
    case TX_BYTE_MEMORY:
        return "BYTE_MEMORY";
    case TX_MUTEX_SUSP:
        return "MUTEX_SUSP";
    default:
        return "OTHER";
    }
}

/** @brief 扫描栈区未改写的 0xEF 哨兵字节，估算线程历史最高栈占用字节数。
 *  @param thread 目标线程控制块（须启用 TX_ENABLE_STACK_CHECKING 才有官方 0xEF 填充）。
 *  @return 已使用栈字节数（估算值）。
 */
static inline ULONG tx_example_stack_high_water(const TX_THREAD *thread)
{
    if (thread == TX_NULL || thread->tx_thread_stack_start == TX_NULL)
    {
        return 0u;
    }
    const UCHAR *start = (const UCHAR *)thread->tx_thread_stack_start;
    ULONG total = thread->tx_thread_stack_size;
    ULONG free_bytes = 0u;
    while (free_bytes < total && start[free_bytes] == (UCHAR)TX_STACK_FILL)
    {
        ++free_bytes;
    }
    return total - free_bytes;
}

#endif /* TX_EXAMPLE_COMMON_H */
