/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 计数信号量示例：突发生产者一次释放多个事件计数，消费者逐个消费并观察剩余计数。
 */
#include "tx_example_common.h"

#define TAG "TX_SEM_CNT"
#define EVENTS_PER_BURST 4u

static TX_THREAD g_producer_thread;
static TX_THREAD g_consumer_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_producer_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_consumer_stack[TX_EX_STACK_SMALL];

static TX_SEMAPHORE g_event_sem;

static volatile ULONG g_total_produced = 0u;
static volatile ULONG g_total_consumed = 0u;

/** @brief 突发生产者线程：每 500 ms 连续释放 4 次计数信号量，模拟批量到达事件。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void producer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG burst = 0u;

    EXAMPLE_LOG_INFO(TAG, "counting semaphore demo started (burst=%u)", (unsigned)EVENTS_PER_BURST);
    for (;;)
    {
        ++burst;

        /* 先查询突发前是否有挂起等待的消费者：若有，第 1 次 put 会直接唤醒该线程而不累加计数。 */
        ULONG susp_before = 0u;
        EXAMPLE_CHECK(
            tx_semaphore_info_get(&g_event_sem, TX_NULL, TX_NULL, TX_NULL, &susp_before, TX_NULL));

        for (UINT i = 0u; i < EVENTS_PER_BURST; ++i)
        {
            EXAMPLE_CHECK(tx_semaphore_put(&g_event_sem));
            g_total_produced++;
        }

        ULONG queued_after = 0u;
        EXAMPLE_CHECK(
            tx_semaphore_info_get(&g_event_sem, TX_NULL, &queued_after, TX_NULL, TX_NULL, TX_NULL));
        ULONG direct_handoff = (susp_before > 0u) ? 1u : 0u;
        EXAMPLE_ASSERT(queued_after == (EVENTS_PER_BURST - direct_handoff));

        EXAMPLE_LOG_INFO(TAG, "burst=%lu produced=+%u direct_wake=%lu queued=%lu total=%lu", burst,
                         (unsigned)EVENTS_PER_BURST, direct_handoff, queued_after,
                         g_total_produced);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(500u)));
    }
}

/** @brief 消费者线程：逐个取出累计的信号量计数并模拟 40 ms 处理耗时。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void consumer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        /* 每调用一次 tx_semaphore_get() 消费 1 个计数，直到计数归 0 后重新挂起等待。 */
        EXAMPLE_CHECK(tx_semaphore_get(&g_event_sem, TX_WAIT_FOREVER));
        g_total_consumed++;

        ULONG remaining = 0u;
        EXAMPLE_CHECK(
            tx_semaphore_info_get(&g_event_sem, TX_NULL, &remaining, TX_NULL, TX_NULL, TX_NULL));

        example_platform_heartbeat(g_total_consumed);
        EXAMPLE_LOG_INFO(TAG, "consumed=%lu remaining=%lu", g_total_consumed, remaining);

        /* 模拟每条事件 40 ms 处理时间（4 条共 160 ms < 500 ms 突发周期，不会无限积压）。 */
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(40u)));
    }
}

/** @brief 创建初值为 0 的计数信号量与突发生产、逐条消费线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    UINT status = tx_semaphore_create(&g_event_sem, "event_sem", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_producer_thread, "producer", producer_thread_entry, 0u,
                              g_producer_stack, sizeof(g_producer_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_consumer_thread, "consumer", consumer_thread_entry, 0u,
                            g_consumer_stack, sizeof(g_consumer_stack), TX_EX_PRIO_MEDIUM,
                            TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
}
