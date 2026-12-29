/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 经典单生产者-单消费者模型示例：利用消息队列解耦突发生产与匀速消费。
 */
#include "tx_example_common.h"

#define TAG "TX_Q_PC"

#define QUEUE_CAPACITY 8u
#define BURST_SIZE 3u

/** @brief 生产任务项：包含单调序号与入队时刻，用于统计排队延迟。 */
typedef struct work_item_s
{
    ULONG item_id;
    ULONG produced_tick;
} work_item_t;

_Static_assert(sizeof(work_item_t) == 2u * sizeof(ULONG), "work_item_t must be TX_2_ULONG");

static TX_QUEUE g_work_queue;
static ULONG g_queue_storage[QUEUE_CAPACITY * TX_2_ULONG];

static TX_THREAD g_producer_thread;
static TX_THREAD g_consumer_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_producer_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_consumer_stack[TX_EX_STACK_SMALL];

/** @brief 生产者线程：周期性突发产生 3 条任务，利用队列缓冲与背压平抑速率差异。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void producer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG next_id = 0u;

    EXAMPLE_LOG_INFO(TAG, "producer started (burst=%u every 240 ms)", (unsigned)BURST_SIZE);
    for (;;)
    {
        for (ULONG i = 0u; i < BURST_SIZE; ++i)
        {
            work_item_t item;
            ++next_id;
            item.item_id = next_id;
            item.produced_tick = tx_time_get();

            /* 若消费较慢导致队列已满，生产者自动在此处背压挂起。 */
            EXAMPLE_CHECK(tx_queue_send(&g_work_queue, &item, TX_WAIT_FOREVER));
        }

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(240u)));
    }
}

/** @brief 消费者线程：按 FIFO 顺序匀速处理队列中的每条任务并观测排队深度与延迟。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void consumer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG expected_id = 1u;

    EXAMPLE_LOG_INFO(TAG, "consumer started (60 ms/item)");
    for (;;)
    {
        work_item_t item = {0u, 0u};
        ULONG enqueued = 0u;

        EXAMPLE_CHECK(tx_queue_receive(&g_work_queue, &item, TX_WAIT_FOREVER));
        EXAMPLE_ASSERT(item.item_id == expected_id);
        ++expected_id;

        /* 模拟每条任务 60 ms 的业务处理耗时。 */
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(60u)));

        ULONG wait_ms =
            example_ticks_to_ms(example_ticks_elapsed(item.produced_tick, tx_time_get()));
        EXAMPLE_CHECK(tx_queue_info_get(&g_work_queue, TX_NULL, &enqueued, TX_NULL, TX_NULL,
                                        TX_NULL, TX_NULL));

        example_platform_heartbeat(item.item_id);
        EXAMPLE_LOG_INFO(TAG, "consumed id=%lu total_latency=%lu ms backlog=%lu", item.item_id,
                         wait_ms, enqueued);
    }
}

/** @brief 创建任务队列以及生产者、消费者线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_queue_create(&g_work_queue, "pc_queue", TX_2_ULONG, g_queue_storage,
                                  sizeof(g_queue_storage));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    /* 生产者优先级略高于消费者，模拟外部采集突发入队后由后台线程顺序消化。 */
    status = tx_thread_create(&g_producer_thread, "pc_prod", producer_thread_entry, 0u,
                              g_producer_stack, sizeof(g_producer_stack), TX_EX_PRIO_MEDIUM,
                              TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_consumer_thread, "pc_cons", consumer_thread_entry, 0u,
                            g_consumer_stack, sizeof(g_consumer_stack), TX_EX_PRIO_LOW,
                            TX_EX_PRIO_LOW, TX_NO_TIME_SLICE, TX_AUTO_START);
}
