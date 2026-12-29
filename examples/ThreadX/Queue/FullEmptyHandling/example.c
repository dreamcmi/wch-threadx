/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 队列满/空边界处理与紧急消息插队（tx_queue_front_send）示例。
 */
#include "tx_example_common.h"

#define TAG "TX_Q_FRONT"

#define QUEUE_CAPACITY 4u
#define MSG_KIND_NORMAL 0u
#define MSG_KIND_URGENT 1u

/** @brief 2-ULONG 队列消息：区分普通消息与紧急插队消息。 */
typedef struct queue_msg_s
{
    ULONG kind;
    ULONG seq;
} queue_msg_t;

_Static_assert(sizeof(queue_msg_t) == 2u * sizeof(ULONG), "queue_msg_t must be TX_2_ULONG");

static TX_QUEUE g_queue;
static ULONG g_queue_storage[QUEUE_CAPACITY * TX_2_ULONG];
static TX_SEMAPHORE g_prod_go_sem;

static TX_THREAD g_producer_thread;
static TX_THREAD g_consumer_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_producer_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_consumer_stack[TX_EX_STACK_SMALL];

/** @brief 生产者线程：先发 3 条普通消息，再用 tx_queue_front_send() 插队并验证满队列边界。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void producer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;
    ULONG dropped = 0u;

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_prod_go_sem, TX_WAIT_FOREVER));
        ++round;

        /* 1. 依次向队尾写入 3 条普通 FIFO 消息（占据 3/4 槽位）。 */
        for (ULONG i = 1u; i <= 3u; ++i)
        {
            queue_msg_t normal = {MSG_KIND_NORMAL, round * 10u + i};
            EXAMPLE_CHECK(tx_queue_send(&g_queue, &normal, TX_NO_WAIT));
        }

        /* 2. 使用 tx_queue_front_send() 将紧急告警插到队头（占据第 4/4 槽位）。 */
        queue_msg_t urgent = {MSG_KIND_URGENT, round * 10u + 9u};
        EXAMPLE_CHECK(tx_queue_front_send(&g_queue, &urgent, TX_NO_WAIT));

        /* 3. 队列此时已满，普通发送和队头插队在 TX_NO_WAIT 下都应返回 TX_QUEUE_FULL。 */
        queue_msg_t overflow = {MSG_KIND_NORMAL, round * 10u + 4u};
        UINT st_tail = tx_queue_send(&g_queue, &overflow, TX_NO_WAIT);
        EXAMPLE_CHECK_STATUS(st_tail, TX_QUEUE_FULL);
        ++dropped;

        UINT st_front = tx_queue_front_send(&g_queue, &overflow, TX_NO_WAIT);
        EXAMPLE_CHECK_STATUS(st_front, TX_QUEUE_FULL);
        ++dropped;

        EXAMPLE_LOG_INFO(TAG, "round=%lu queued 3 normal + 1 urgent; full drops=%lu", round,
                         dropped);
    }
}

/** @brief 消费者线程：验证空边界、紧急消息优先出队、其余消息保持 FIFO 以及再次空边界。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void consumer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    for (;;)
    {
        queue_msg_t rx = {0u, 0u};
        ULONG enqueued = 0u;
        ULONG available = 0u;

        ++round;

        /* 1. 空队列边界检测。 */
        EXAMPLE_CHECK_STATUS(tx_queue_receive(&g_queue, &rx, TX_NO_WAIT), TX_QUEUE_EMPTY);

        /* 通知生产者批量写入并短暂休眠让生产者把队列填满。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_prod_go_sem));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(50u)));

        /* 2. 满队列状态校验。 */
        EXAMPLE_CHECK(
            tx_queue_info_get(&g_queue, TX_NULL, &enqueued, &available, TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(enqueued == QUEUE_CAPACITY);
        EXAMPLE_ASSERT(available == 0u);

        /* 3. 第 1 条出队的必须是后发先至的紧急消息。 */
        EXAMPLE_CHECK(tx_queue_receive(&g_queue, &rx, TX_NO_WAIT));
        EXAMPLE_ASSERT(rx.kind == MSG_KIND_URGENT);
        EXAMPLE_ASSERT(rx.seq == round * 10u + 9u);
        EXAMPLE_LOG_INFO(TAG, "round=%lu 1st recv URGENT seq=%lu", round, rx.seq);

        /* 4. 随后 3 条普通消息仍严格按先进先出顺序到达。 */
        for (ULONG i = 1u; i <= 3u; ++i)
        {
            EXAMPLE_CHECK(tx_queue_receive(&g_queue, &rx, TX_NO_WAIT));
            EXAMPLE_ASSERT(rx.kind == MSG_KIND_NORMAL);
            EXAMPLE_ASSERT(rx.seq == round * 10u + i);
        }

        /* 5. 排空后再次探测返回 TX_QUEUE_EMPTY。 */
        EXAMPLE_CHECK_STATUS(tx_queue_receive(&g_queue, &rx, TX_NO_WAIT), TX_QUEUE_EMPTY);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu drained 3 normal in FIFO order, queue empty again", round);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(450u)));
    }
}

/** @brief 创建队列、信号量与收发线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_queue_create(&g_queue, "front_queue", TX_2_ULONG, g_queue_storage,
                                  sizeof(g_queue_storage));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_semaphore_create(&g_prod_go_sem, "prod_go", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_consumer_thread, "q_front_cons", consumer_thread_entry, 0u,
                              g_consumer_stack, sizeof(g_consumer_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_producer_thread, "q_front_prod", producer_thread_entry, 0u,
                            g_producer_stack, sizeof(g_producer_stack), TX_EX_PRIO_MEDIUM,
                            TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
}
