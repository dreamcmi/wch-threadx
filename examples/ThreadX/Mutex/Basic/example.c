/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 互斥量基础示例：演示 tx_mutex_create / tx_mutex_get / tx_mutex_put 串行化
 *        临界区访问，并验证互斥量所有权规则（非持有线程解锁返回 TX_NOT_OWNED）。
 */
#include "tx_example_common.h"

#define TAG "TX_MTX_BASIC"

static TX_THREAD g_worker_a_thread;
static TX_THREAD g_worker_b_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_worker_a_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_worker_b_stack[TX_EX_STACK_SMALL];

static TX_MUTEX g_mutex;

static volatile ULONG g_shared_seq = 0u;
static volatile UINT g_active_in_cs = 0u;

/** @brief 互斥临界区工作线程公共入口：加锁 -> 核验独占 -> 持有 60 ms -> 解锁。
 *  @param thread_input 线程编号（1 表示 A，2 表示 B）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    UINT id = (UINT)thread_input;

    if (id == 1u)
    {
        /* 验证所有权语义：尚未持有互斥量时调用 tx_mutex_put() 必然返回 TX_NOT_OWNED。 */
        EXAMPLE_CHECK_STATUS(tx_mutex_put(&g_mutex), TX_NOT_OWNED);
        EXAMPLE_LOG_INFO(TAG, "basic mutex demo started (unowned put -> TX_NOT_OWNED verified)");
    }

    for (;;)
    {
        /* 获取互斥量；若对端正处于临界区内，本线程将自动挂起直到对端解锁。 */
        EXAMPLE_CHECK(tx_mutex_get(&g_mutex, TX_WAIT_FOREVER));

        /* 断言临界区内绝无第二个线程并发进入。 */
        EXAMPLE_ASSERT(g_active_in_cs == 0u);
        g_active_in_cs = id;
        ULONG before = g_shared_seq;

        /* 故意在持锁期间休眠 60 ms 制造锁竞争，确认对端线程被互斥量可靠挡在临界区外。 */
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(60u)));

        EXAMPLE_ASSERT(g_active_in_cs == id);
        EXAMPLE_ASSERT(g_shared_seq == before);
        g_shared_seq = before + 1u;
        g_active_in_cs = 0u;
        ULONG seq_now = g_shared_seq;

        /* 只有当前持有该互斥量的线程才允许调用 tx_mutex_put() 解锁。 */
        EXAMPLE_CHECK(tx_mutex_put(&g_mutex));

        if (id == 1u)
        {
            example_platform_heartbeat(seq_now);
        }
        EXAMPLE_LOG_INFO(TAG, "worker=%u critical section done seq=%lu", id, seq_now);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(120u)));
    }
}

/** @brief 创建启用优先级继承（TX_INHERIT）的基础互斥量与两个竞争线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    /* 常规互斥量推荐默认开启 TX_INHERIT，防止跨优先级竞争时产生优先级反转。 */
    UINT status = tx_mutex_create(&g_mutex, "basic_mtx", TX_INHERIT);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_worker_a_thread, "mtx_a", worker_thread_entry, 1u,
                              g_worker_a_stack, sizeof(g_worker_a_stack), TX_EX_PRIO_MEDIUM,
                              TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_worker_b_thread, "mtx_b", worker_thread_entry, 2u, g_worker_b_stack,
                            sizeof(g_worker_b_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
