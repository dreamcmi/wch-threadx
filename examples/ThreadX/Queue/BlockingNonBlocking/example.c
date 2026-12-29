/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 队列阻塞与非阻塞收发对比示例：验证 TX_WAIT_FOREVER 与 TX_NO_WAIT 行为。
 */
#include "tx_example_common.h"

#define TAG "TX_Q_MODE"

#define QUEUE_CAPACITY 4u

static TX_QUEUE g_queue;
static ULONG g_queue_storage[QUEUE_CAPACITY];

/* 用于每轮测试起点同步，避免两个线程因睡眠抖动发生阶段错位。 */
static TX_SEMAPHORE g_start_sem;

static TX_THREAD g_producer_thread;
static TX_THREAD g_consumer_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_producer_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_consumer_stack[TX_EX_STACK_SMALL];

/** @brief 生产者线程：演示非阻塞写满返回 TX_QUEUE_FULL，随后阻塞发送直至被消费唤醒。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void producer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    for (;;)
    {
        /* 等待消费者完成空队列非阻塞探测后开始本轮发送。 */
        EXAMPLE_CHECK(tx_semaphore_get(&g_start_sem, TX_WAIT_FOREVER));
        ++round;

        /* 阶段 2：连续使用 TX_NO_WAIT 填满 4 个槽位。 */
        for (ULONG i = 0u; i < QUEUE_CAPACITY; ++i)
        {
            ULONG msg = round * 100u + i;
            EXAMPLE_CHECK(tx_queue_send(&g_queue, &msg, TX_NO_WAIT));
        }

        /* 队列已满时再次使用 TX_NO_WAIT，应立即返回 TX_QUEUE_FULL 而不阻塞。 */
        ULONG overflow_msg = round * 100u + 99u;
        UINT status = tx_queue_send(&g_queue, &overflow_msg, TX_NO_WAIT);
        EXAMPLE_CHECK_STATUS(status, TX_QUEUE_FULL);
        EXAMPLE_LOG_INFO(TAG, "round=%lu non-blocking send on full -> %s", round,
                         example_tx_status_str(status));

        /* 阶段 3：改用 TX_WAIT_FOREVER 发送第 5 条消息，线程挂起直到消费者取走至少 1 条。 */
        ULONG blocking_msg = round * 100u + QUEUE_CAPACITY;
        EXAMPLE_LOG_INFO(TAG, "round=%lu blocking send msg=%lu (suspending)", round, blocking_msg);
        EXAMPLE_CHECK(tx_queue_send(&g_queue, &blocking_msg, TX_WAIT_FOREVER));
        EXAMPLE_LOG_INFO(TAG, "round=%lu blocking send resumed", round);

        /* 阶段 4：稍后发送第 6 条消息，唤醒正在空队列上阻塞等待的消费者。 */
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(80u)));
        ULONG wakeup_msg = round * 100u + QUEUE_CAPACITY + 1u;
        EXAMPLE_CHECK(tx_queue_send(&g_queue, &wakeup_msg, TX_WAIT_FOREVER));
    }
}

/** @brief 消费者线程（高优先级）：演示非阻塞空队列返回 TX_QUEUE_EMPTY，及阻塞接收唤醒。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void consumer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    for (;;)
    {
        ULONG msg = 0u;
        ULONG enqueued = 0u;
        ULONG suspended = 0u;

        ++round;

        /* 阶段 1：空队列非阻塞接收，立即返回 TX_QUEUE_EMPTY。 */
        UINT status = tx_queue_receive(&g_queue, &msg, TX_NO_WAIT);
        EXAMPLE_CHECK_STATUS(status, TX_QUEUE_EMPTY);
        EXAMPLE_LOG_INFO(TAG, "round=%lu non-blocking recv on empty -> %s", round,
                         example_tx_status_str(status));

        /* 放行生产者并休眠 50 ms，让生产者填满队列并阻塞在满队列发送调用上。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_start_sem));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(50u)));

        /* 核对队列确实已满且有 1 个发送线程挂起等待空位。 */
        EXAMPLE_CHECK(
            tx_queue_info_get(&g_queue, TX_NULL, &enqueued, TX_NULL, TX_NULL, &suspended, TX_NULL));
        EXAMPLE_ASSERT(enqueued == QUEUE_CAPACITY);
        EXAMPLE_ASSERT(suspended == 1u);

        /* 连续接收前 5 条消息：取走第 1 条时，内核自动将挂起发送者的第 5 条拷入队尾并唤醒之。 */
        for (ULONG i = 0u; i < QUEUE_CAPACITY + 1u; ++i)
        {
            EXAMPLE_CHECK(tx_queue_receive(&g_queue, &msg, TX_WAIT_FOREVER));
            EXAMPLE_ASSERT(msg == round * 100u + i);
        }

        /* 阶段 4：队列再次为空，使用 TX_WAIT_FOREVER 阻塞等待生产者发送第 6 条消息。 */
        EXAMPLE_CHECK(tx_queue_receive(&g_queue, &msg, TX_WAIT_FOREVER));
        EXAMPLE_ASSERT(msg == round * 100u + QUEUE_CAPACITY + 1u);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu blocking recv got wakeup msg=%lu", round, msg);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(350u)));
    }
}

/** @brief 创建队列、阶段同步信号量以及消费者/生产者线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_queue_create(&g_queue, "mode_queue", TX_1_ULONG, g_queue_storage,
                                  sizeof(g_queue_storage));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_semaphore_create(&g_start_sem, "start_sem", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_consumer_thread, "q_cons", consumer_thread_entry, 0u,
                              g_consumer_stack, sizeof(g_consumer_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_producer_thread, "q_prod", producer_thread_entry, 0u,
                            g_producer_stack, sizeof(g_producer_stack), TX_EX_PRIO_MEDIUM,
                            TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
}
