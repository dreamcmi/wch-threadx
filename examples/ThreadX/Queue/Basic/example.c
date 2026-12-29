/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 消息队列基础示例：演示静态队列创建、发送、接收与状态查询。
 */
#include "tx_example_common.h"

#define TAG "TX_Q_BASIC"

/* 队列可容纳 8 条 1-ULONG（32 位）消息，总缓冲 8 * sizeof(ULONG) = 32 字节。 */
#define QUEUE_CAPACITY 8u
#define QUEUE_MSG_WORDS TX_1_ULONG

static TX_QUEUE g_msg_queue;
static ULONG g_queue_storage[QUEUE_CAPACITY * QUEUE_MSG_WORDS];

static TX_THREAD g_sender_thread;
static TX_THREAD g_receiver_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_sender_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_receiver_stack[TX_EX_STACK_SMALL];

/** @brief 发送线程入口：周期递增序号并阻塞写入消息队列。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void sender_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG seq = 0u;

    EXAMPLE_LOG_INFO(TAG, "sender started");
    for (;;)
    {
        ++seq;
        /* tx_queue_send() 按值拷贝 TX_1_ULONG 字节，发送返回后局部变量可立即复用。 */
        EXAMPLE_CHECK(tx_queue_send(&g_msg_queue, &seq, TX_WAIT_FOREVER));
        EXAMPLE_LOG_INFO(TAG, "sent seq=%lu", seq);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(400u)));
    }
}

/** @brief 接收线程入口：阻塞等待队列消息，校验递增序号并查询队列余量。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void receiver_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG expected_seq = 1u;

    EXAMPLE_LOG_INFO(TAG, "receiver started");
    for (;;)
    {
        ULONG received = 0u;
        ULONG enqueued = 0u;
        ULONG available = 0u;

        /* 队列为空时线程进入 TX_QUEUE_SUSP 态让出 CPU，不会忙等待。 */
        EXAMPLE_CHECK(tx_queue_receive(&g_msg_queue, &received, TX_WAIT_FOREVER));
        EXAMPLE_ASSERT(received == expected_seq);
        ++expected_seq;

        /* 查询当前排队消息数与剩余槽位数（单位均为消息条数，而非字节数）。 */
        EXAMPLE_CHECK(tx_queue_info_get(&g_msg_queue, TX_NULL, &enqueued, &available, TX_NULL,
                                        TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(enqueued + available == QUEUE_CAPACITY);

        example_platform_heartbeat(received);
        EXAMPLE_LOG_INFO(TAG, "recv seq=%lu enqueued=%lu avail=%lu", received, enqueued, available);
    }
}

/** @brief 创建消息队列、发送线程与接收线程。
 *  @return TX_SUCCESS 表示全部创建成功。
 */
UINT example_init(void)
{
    /* 创建队列前缓冲区须按 ULONG 对齐，queue_size 须为字节数且至少容纳 1 条消息。 */
    UINT status = tx_queue_create(&g_msg_queue, "basic_queue", QUEUE_MSG_WORDS, g_queue_storage,
                                  sizeof(g_queue_storage));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    /* 接收线程优先级高于发送线程，消息入队后可立即被取走并打印。 */
    status = tx_thread_create(&g_receiver_thread, "q_recv", receiver_thread_entry, 0u,
                              g_receiver_stack, sizeof(g_receiver_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_sender_thread, "q_send", sender_thread_entry, 0u, g_sender_stack,
                            sizeof(g_sender_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
