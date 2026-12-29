/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 单线程创建示例：使用静态控制块与静态栈创建一个周期运行的线程。
 */
#include "tx_example_common.h"

#define TAG "TX_SINGLE"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[TX_EX_STACK_SMALL];

/** @brief 工作线程入口：每 500 ms 休眠一次，递增计数并输出心跳日志。
 *  @param thread_input 创建线程时传入的无符号整型参数（本例未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG cycle = 0u;

    EXAMPLE_LOG_INFO(TAG, "single worker thread started");
    for (;;)
    {
        /* 使用 tx_thread_sleep() 主动让出 CPU，避免忙等待占用处理器。 */
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(500u)));
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_LOG_INFO(TAG, "cycle=%lu tick=%lu", cycle, tx_time_get());
    }
}

/** @brief 创建单个自动启动的静态工作线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    /* 参数依次为：控制块、名称、入口、入口参数、栈底、栈字节数、
       优先级、抢占阈值（与优先级相同表示允许任何更高优先级抢占）、时间片、自动启动。 */
    return tx_thread_create(&g_worker_thread, "worker", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
