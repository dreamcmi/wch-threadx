/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 多生产者-多消费者（MPMC）并发收发示例：多路写入共享队列并按来源统计消费分布。
 */
#include "tx_example_common.h"

#define TAG "TX_Q_MPMC"

#define PRODUCER_COUNT 2u
#define CONSUMER_COUNT 2u
#define QUEUE_CAPACITY 12u

/** @brief 带生产者来源标识的消息结构（2-ULONG）。 */
typedef struct mpmc_msg_s
{
    ULONG producer_id;
    ULONG seq;
} mpmc_msg_t;

_Static_assert(sizeof(mpmc_msg_t) == 2u * sizeof(ULONG), "mpmc_msg_t must be TX_2_ULONG");

static TX_QUEUE g_work_queue;
static ULONG g_queue_storage[QUEUE_CAPACITY * TX_2_ULONG];

/* 使用互斥锁保护共享统计计数与格式化日志输出，避免多消费者交错改写。 */
static TX_MUTEX g_stats_mutex;
static ULONG g_from_producer[PRODUCER_COUNT];
static ULONG g_by_consumer[CONSUMER_COUNT];
static ULONG g_last_seq_from[PRODUCER_COUNT];
static ULONG g_total_consumed = 0u;

static TX_THREAD g_producer_threads[PRODUCER_COUNT];
static TX_THREAD g_consumer_threads[CONSUMER_COUNT];
static EXAMPLE_STACK_ALIGN UCHAR g_producer_stacks[PRODUCER_COUNT][TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_consumer_stacks[CONSUMER_COUNT][TX_EX_STACK_SMALL];

/** @brief 生产者线程入口：按各自周期向共享队列发送带 producer_id 的递增序号消息。
 *  @param producer_id 生产者编号（0 或 1）。
 */
static void producer_thread_entry(ULONG producer_id)
{
    const ULONG period_ms = (producer_id == 0u) ? 180u : 250u;
    ULONG seq = 0u;

    for (;;)
    {
        mpmc_msg_t msg;
        ++seq;
        msg.producer_id = producer_id;
        msg.seq = seq;

        /* TX_QUEUE 内部已关中断保护，支持多生产者安全并发写入同一队列。 */
        EXAMPLE_CHECK(tx_queue_send(&g_work_queue, &msg, TX_WAIT_FOREVER));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(period_ms)));
    }
}

/** @brief 消费者线程入口：多线程并发从共享队列抢占消息，统计各来源与各消费者吞吐。
 *  @param consumer_id 消费者编号（0 或 1）。
 */
static void consumer_thread_entry(ULONG consumer_id)
{
    for (;;)
    {
        mpmc_msg_t msg = {0u, 0u};

        /* 多个消费者同时阻塞在同一队列时，消息由内核按挂起队列顺序公平分发。 */
        EXAMPLE_CHECK(tx_queue_receive(&g_work_queue, &msg, TX_WAIT_FOREVER));
        EXAMPLE_ASSERT(msg.producer_id < PRODUCER_COUNT);

        /* 模拟业务处理（不同消费者并行执行，无需持锁）。 */
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(50u)));

        /* 仅在更新共享统计与输出汇总日志时短暂持有互斥锁。 */
        EXAMPLE_CHECK(tx_mutex_get(&g_stats_mutex, TX_WAIT_FOREVER));

        g_from_producer[msg.producer_id]++;
        g_by_consumer[consumer_id]++;
        g_last_seq_from[msg.producer_id] = msg.seq;
        g_total_consumed++;
        ULONG total = g_total_consumed;

        example_platform_heartbeat(total);
        if ((total % 4u) == 0u)
        {
            EXAMPLE_LOG_INFO(TAG, "total=%lu from(P0=%lu,P1=%lu) by(C0=%lu,C1=%lu) last=(%lu,%lu)",
                             total, g_from_producer[0], g_from_producer[1], g_by_consumer[0],
                             g_by_consumer[1], g_last_seq_from[0], g_last_seq_from[1]);
        }

        EXAMPLE_CHECK(tx_mutex_put(&g_stats_mutex));
    }
}

/** @brief 创建共享队列、统计互斥锁，以及 2 个生产者和 2 个消费者线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    static TX_NAME_CONST CHAR *const k_prod_names[PRODUCER_COUNT] = {"mpmc_p0", "mpmc_p1"};
    static TX_NAME_CONST CHAR *const k_cons_names[CONSUMER_COUNT] = {"mpmc_c0", "mpmc_c1"};

    UINT status = tx_queue_create(&g_work_queue, "mpmc_queue", TX_2_ULONG, g_queue_storage,
                                  sizeof(g_queue_storage));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_mutex_create(&g_stats_mutex, "mpmc_stats", TX_INHERIT);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    for (ULONG i = 0u; i < CONSUMER_COUNT; ++i)
    {
        status =
            tx_thread_create(&g_consumer_threads[i], k_cons_names[i], consumer_thread_entry, i,
                             g_consumer_stacks[i], sizeof(g_consumer_stacks[i]), TX_EX_PRIO_MEDIUM,
                             TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
        if (status != TX_SUCCESS)
        {
            return status;
        }
    }

    for (ULONG i = 0u; i < PRODUCER_COUNT; ++i)
    {
        status =
            tx_thread_create(&g_producer_threads[i], k_prod_names[i], producer_thread_entry, i,
                             g_producer_stacks[i], sizeof(g_producer_stacks[i]), TX_EX_PRIO_HIGH,
                             TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
        if (status != TX_SUCCESS)
        {
            return status;
        }
    }

    return TX_SUCCESS;
}
