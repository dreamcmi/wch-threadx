/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 队列清空（tx_queue_flush）示例：丢弃积压消息并唤醒阻塞在满队列上的发送线程。
 */
#include "tx_example_common.h"

#define TAG "TX_Q_FLUSH"

#define QUEUE_CAPACITY 4u

static TX_QUEUE g_queue;
static ULONG g_queue_storage[QUEUE_CAPACITY];
static TX_SEMAPHORE g_next_round_sem;

static TX_THREAD g_producer_thread;
static TX_THREAD g_controller_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_producer_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_controller_stack[TX_EX_STACK_SMALL];

/* 记录发送线程被 tx_queue_flush() 唤醒的次数，由高优先级生产者写、控制线程核对。 */
static volatile ULONG g_woken_by_flush = 0u;

/** @brief 高优先级生产者：填满队列后继续阻塞发送，触发满队列挂起等待控制线程执行清空。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void producer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    for (;;)
    {
        ++round;

        /* 1. 快速填满队列的全部 4 个槽位（模拟消费停滞导致消息积压）。 */
        for (ULONG i = 0u; i < QUEUE_CAPACITY; ++i)
        {
            ULONG stale = round * 100u + i;
            EXAMPLE_CHECK(tx_queue_send(&g_queue, &stale, TX_NO_WAIT));
        }

        /* 2. 尝试继续阻塞发送第 5 条消息：线程进入 TX_QUEUE_SUSP，自动让出 CPU 给控制线程。 */
        ULONG blocked_msg = round * 100u + 99u;
        UINT status = tx_queue_send(&g_queue, &blocked_msg, TX_WAIT_FOREVER);

        /* ThreadX 语义：tx_queue_flush() 会丢弃队列内消息及挂起发送者的待发消息，
           并以 TX_SUCCESS 唤醒挂起在满队列上的发送线程。 */
        EXAMPLE_CHECK_STATUS(status, TX_SUCCESS);
        g_woken_by_flush++;
        EXAMPLE_LOG_INFO(TAG, "round=%lu producer resumed by flush (woken=%lu)", round,
                         g_woken_by_flush);

        /* 等待控制线程完成状态检查与休眠后再开始下一轮。 */
        EXAMPLE_CHECK(tx_semaphore_get(&g_next_round_sem, TX_WAIT_FOREVER));
    }
}

/** @brief 控制线程（中优先级）：在生产者因队列满挂起后调用 tx_queue_flush() 并校验清空结果。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void controller_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    for (;;)
    {
        ULONG enqueued = 0u;
        ULONG available = 0u;
        ULONG suspended = 0u;
        TX_THREAD *first_susp = TX_NULL;
        ULONG check_msg = 0u;

        ++round;

        /* 由于生产者优先级更高，控制线程此刻能运行即说明生产者已阻塞在满队列上。 */
        EXAMPLE_CHECK(tx_queue_info_get(&g_queue, TX_NULL, &enqueued, &available, &first_susp,
                                        &suspended, TX_NULL));
        EXAMPLE_ASSERT(enqueued == QUEUE_CAPACITY);
        EXAMPLE_ASSERT(available == 0u);
        EXAMPLE_ASSERT(suspended == 1u);
        EXAMPLE_ASSERT(first_susp == &g_producer_thread);

        EXAMPLE_LOG_INFO(TAG, "round=%lu before flush: enqueued=%lu suspended=%lu", round, enqueued,
                         suspended);

        /* 执行清空：丢弃积压的 4 条消息，并立即唤醒挂起的高优先级生产者。 */
        EXAMPLE_CHECK(tx_queue_flush(&g_queue));

        /* 生产者优先级更高，在回到控制线程前已确认唤醒并自增 g_woken_by_flush。 */
        EXAMPLE_ASSERT(g_woken_by_flush == round);

        /* 验证清空后队列为空（连同挂起生产者的第 5 条待发消息也已被一并丢弃）。 */
        EXAMPLE_CHECK(tx_queue_info_get(&g_queue, TX_NULL, &enqueued, &available, TX_NULL,
                                        &suspended, TX_NULL));
        EXAMPLE_ASSERT(enqueued == 0u);
        EXAMPLE_ASSERT(available == QUEUE_CAPACITY);
        EXAMPLE_ASSERT(suspended == 0u);
        EXAMPLE_CHECK_STATUS(tx_queue_receive(&g_queue, &check_msg, TX_NO_WAIT), TX_QUEUE_EMPTY);

        /* 验证清空后的队列仍可正常收发新消息。 */
        ULONG fresh = 0x5A000000UL | round;
        EXAMPLE_CHECK(tx_queue_send(&g_queue, &fresh, TX_NO_WAIT));
        EXAMPLE_CHECK(tx_queue_receive(&g_queue, &check_msg, TX_NO_WAIT));
        EXAMPLE_ASSERT(check_msg == fresh);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu after flush: empty & verified fresh=0x%08lx", round,
                         check_msg);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(450u)));
        EXAMPLE_CHECK(tx_semaphore_put(&g_next_round_sem));
    }
}

/** @brief 创建队列、回合信号量以及生产者/控制线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_queue_create(&g_queue, "flush_queue", TX_1_ULONG, g_queue_storage,
                                  sizeof(g_queue_storage));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_semaphore_create(&g_next_round_sem, "next_round", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    /* 生产者优先级高于控制线程，确保每次都是先写满并挂起，再由控制线程精确执行清空。 */
    status = tx_thread_create(&g_producer_thread, "q_flush_prod", producer_thread_entry, 0u,
                              g_producer_stack, sizeof(g_producer_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_controller_thread, "q_flush_ctrl", controller_thread_entry, 0u,
                            g_controller_stack, sizeof(g_controller_stack), TX_EX_PRIO_MEDIUM,
                            TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
}
