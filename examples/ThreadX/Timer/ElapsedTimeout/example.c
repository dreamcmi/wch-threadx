/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 耗时统计与递减剩余超时计算示例：在固定总预算内多步等待队列消息。
 */
#include "tx_example_common.h"

#define TAG "TX_TIMEOUT"

static TX_THREAD g_sender_thread;
static TX_THREAD g_receiver_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_sender_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_receiver_stack[TX_EX_STACK_SMALL];
static TX_QUEUE g_pkt_queue;
static ULONG g_pkt_storage[8];
static TX_SEMAPHORE g_start_sem;

static volatile ULONG g_sender_gap_ms = 100u;

/** @brief 模拟分片数据源：每次收到启动信号后，以指定间隔发送 3 个分片。
 *  @param thread_input 线程参数（未使用）。
 */
static void sender_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG seq = 0u;

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_start_sem, TX_WAIT_FOREVER));
        ULONG gap_ticks = example_ms_to_ticks(g_sender_gap_ms);

        for (UINT frag = 1u; frag <= 3u; ++frag)
        {
            EXAMPLE_CHECK(tx_thread_sleep(gap_ticks));
            ULONG msg = ((seq & 0xFFFFu) << 8) | frag;
            /* 即使接收方已超时，容量为 8 的队列也足够暂存本轮剩余分片。 */
            EXAMPLE_CHECK(tx_queue_send(&g_pkt_queue, &msg, TX_NO_WAIT));
        }
        ++seq;
    }
}

/** @brief 演示总超时预算（450 ms）内接收 3 个分片：每次阻塞前重算剩余超时。
 *  @param thread_input 线程参数（未使用）。
 */
static void receiver_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    const ULONG budget_ticks = example_ms_to_ticks(450u);
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "elapsed & remaining timeout demo started (budget=450 ms)");
    for (;;)
    {
        ++round;
        /* 奇数轮：100 ms/片（3 片共 300 ms < 450 ms，应完整收齐）；
           偶数轮：200 ms/片（第 3 片需 600 ms > 450 ms，第 3 次等待应精确超时）。 */
        g_sender_gap_ms = (round % 2u == 1u) ? 100u : 200u;

        /* 清空上一轮可能滞留的分片，再触发发送方。 */
        EXAMPLE_CHECK(tx_queue_flush(&g_pkt_queue));
        ULONG start_tick = tx_time_get();
        EXAMPLE_CHECK(tx_semaphore_put(&g_start_sem));

        UINT received = 0u;
        UINT timed_out = 0u;

        while (received < 3u)
        {
            ULONG now = tx_time_get();
            ULONG remaining = example_timeout_remaining(start_tick, now, budget_ticks);
            if (remaining == 0u || example_timeout_expired(start_tick, now, budget_ticks))
            {
                timed_out = 1u;
                break;
            }

            ULONG msg = 0u;
            /* 关键：传入递减后的 remaining，而非固定的 budget_ticks，确保总耗时不失控。 */
            UINT status = tx_queue_receive(&g_pkt_queue, &msg, remaining);
            if (status == TX_SUCCESS)
            {
                ULONG expected = (((round - 1u) & 0xFFFFu) << 8) | (received + 1u);
                EXAMPLE_ASSERT(msg == expected);
                ++received;
            }
            else if (status == TX_QUEUE_EMPTY)
            {
                timed_out = 1u;
                break;
            }
            else
            {
                EXAMPLE_CHECK(status);
            }
        }

        ULONG elapsed = example_ticks_elapsed(start_tick, tx_time_get());
        ULONG elapsed_ms = example_ticks_to_ms(elapsed);
        if (round % 2u == 1u)
        {
            EXAMPLE_ASSERT(received == 3u && timed_out == 0u);
            EXAMPLE_ASSERT(elapsed >= 3u * example_ms_to_ticks(100u) && elapsed < budget_ticks);
        }
        else
        {
            EXAMPLE_ASSERT(received == 2u && timed_out == 1u);
            EXAMPLE_ASSERT(elapsed == budget_ticks);
        }

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu gap=%lu ms recv=%u/3 timeout=%u elapsed=%lu ms", round,
                         g_sender_gap_ms, received, timed_out, elapsed_ms);

        /* 等待发送方发出本轮剩余分片后再开启下一轮。 */
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(300u)));
    }
}

/** @brief 创建分片队列、同步信号量以及收发线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    EXAMPLE_CHECK(
        tx_queue_create(&g_pkt_queue, "pkt_q", TX_1_ULONG, g_pkt_storage, sizeof(g_pkt_storage)));
    EXAMPLE_CHECK(tx_semaphore_create(&g_start_sem, "start_sem", 0u));
    EXAMPLE_CHECK(tx_thread_create(&g_sender_thread, "sender", sender_thread_entry, 0u,
                                   g_sender_stack, sizeof(g_sender_stack), TX_EX_PRIO_LOW,
                                   TX_EX_PRIO_LOW, TX_NO_TIME_SLICE, TX_AUTO_START));
    return tx_thread_create(&g_receiver_thread, "receiver", receiver_thread_entry, 0u,
                            g_receiver_stack, sizeof(g_receiver_stack), TX_EX_PRIO_MEDIUM,
                            TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
}
