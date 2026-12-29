/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 线程休眠与同优先级主动让出示例：对比 tx_thread_relinquish 与 tx_thread_sleep
 *        的调度语义差异。
 */
#include "tx_example_common.h"

#define TAG "TX_SLEEP_REL"
#define COOP_STEPS_PER_ROUND 3u

static TX_THREAD g_peer_a_thread;
static TX_THREAD g_peer_b_thread;
static TX_THREAD g_reporter_thread;
static TX_EVENT_FLAGS_GROUP g_start;

static EXAMPLE_STACK_ALIGN UCHAR g_peer_a_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_peer_b_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_reporter_stack[TX_EX_STACK_SMALL];

static volatile ULONG g_peer_a_steps = 0u;
static volatile ULONG g_peer_b_steps = 0u;
static volatile ULONG g_handoffs = 0u;
static volatile UINT g_last_peer = 0u;

/** @brief 同优先级协作线程公共入口：先用 tx_thread_relinquish 交替协作，再休眠释放 CPU。
 *  @param thread_input 线程编号（1 表示 Peer A，2 表示 Peer B）。
 */
static void peer_thread_entry(ULONG thread_input)
{
    UINT id = (UINT)thread_input;

    for (;;)
    {
        /* 每轮两个线程各自取走启动位，不让上一轮的休眠相位影响本轮交接。 */
        ULONG actual;
        EXAMPLE_CHECK(
            tx_event_flags_get(&g_start, 1UL << id, TX_OR_CLEAR, &actual, TX_WAIT_FOREVER));
        /* 在无时间片（TX_NO_TIME_SLICE）条件下，同优先级线程只有主动调用
           tx_thread_relinquish() 才会把 CPU 交给同优先级就绪队列中的下一个线程。 */
        for (UINT step = 0u; step < COOP_STEPS_PER_ROUND; ++step)
        {
            if (g_last_peer != 0u && g_last_peer != id)
            {
                g_handoffs++;
            }
            g_last_peer = id;

            if (id == 1u)
            {
                g_peer_a_steps++;
            }
            else
            {
                g_peer_b_steps++;
            }

            /* 仅让出给同优先级或更高优先级的就绪线程，不会让低优先级 reporter 抢占。 */
            tx_thread_relinquish();
        }

        /* 调用 tx_thread_sleep() 使线程离开就绪队列，此时低优先级 reporter 才能获得 CPU。 */
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(300u)));
    }
}

/** @brief 低优先级汇总线程：仅当两个中优先级协作线程均进入休眠时才会被调度执行。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void reporter_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "sleep vs relinquish demo started");
    for (;;)
    {
        ++round;
        /* 两个高优先级同伴都在等待启动位。一次置位同时释放二者，双方休眠后才返回。 */
        g_last_peer = 0u;
        EXAMPLE_CHECK(tx_event_flags_set(&g_start, (1UL << 1) | (1UL << 2), TX_OR));
        ULONG a = g_peer_a_steps;
        ULONG b = g_peer_b_steps;
        ULONG h = g_handoffs;
        EXAMPLE_ASSERT(a == round * COOP_STEPS_PER_ROUND && b == a);
        EXAMPLE_ASSERT(h == round * (2u * COOP_STEPS_PER_ROUND - 1u));
        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu peerA=%lu peerB=%lu handoffs=%lu", round, a, b, h);

        /* 汇总线程最后休眠，下一轮开始前两个同伴已先回到启动位等待。 */
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(300u)));
    }
}

/** @brief 创建两个同优先级协作线程（关闭时间片）与一个低优先级汇总线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    EXAMPLE_CHECK(tx_event_flags_create(&g_start, "peer_start"));
    UINT status = tx_thread_create(&g_peer_a_thread, "peer_a", peer_thread_entry, 1u,
                                   g_peer_a_stack, sizeof(g_peer_a_stack), TX_EX_PRIO_MEDIUM,
                                   TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_peer_b_thread, "peer_b", peer_thread_entry, 2u, g_peer_b_stack,
                              sizeof(g_peer_b_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                              TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_reporter_thread, "reporter", reporter_thread_entry, 0u,
                            g_reporter_stack, sizeof(g_reporter_stack), TX_EX_PRIO_LOW,
                            TX_EX_PRIO_LOW, TX_NO_TIME_SLICE, TX_AUTO_START);
}
