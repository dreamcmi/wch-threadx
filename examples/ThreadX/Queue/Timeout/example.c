/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 队列超时发送与超时接收示例：演示有限等待超时码与超时后恢复处理。
 */
#include "tx_example_common.h"

#define TAG "TX_Q_TMO"

#define QUEUE_CAPACITY 2u
#define RECV_TIMEOUT_MS 150u
#define SEND_TIMEOUT_MS 120u

static TX_QUEUE g_queue;
static ULONG g_queue_storage[QUEUE_CAPACITY];

static TX_SEMAPHORE g_send_phase_sem;
static TX_SEMAPHORE g_done_phase_sem;

static TX_THREAD g_sender_thread;
static TX_THREAD g_receiver_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_sender_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_receiver_stack[TX_EX_STACK_SMALL];

/** @brief 发送线程：填满队列后演示带超时发送返回 TX_QUEUE_FULL，随后在超时窗口内正常通信。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void sender_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_send_phase_sem, TX_WAIT_FOREVER));
        ++round;

        /* 先填满容量为 2 的队列。 */
        for (ULONG i = 0u; i < QUEUE_CAPACITY; ++i)
        {
            ULONG msg = round * 10u + i;
            EXAMPLE_CHECK(tx_queue_send(&g_queue, &msg, TX_NO_WAIT));
        }

        /* 此时接收线程正在休眠，带 120 ms 超时发送第 3 条消息必然超时并返回 TX_QUEUE_FULL。 */
        ULONG extra = round * 10u + 9u;
        ULONG t0 = tx_time_get();
        UINT status = tx_queue_send(&g_queue, &extra, example_ms_to_ticks(SEND_TIMEOUT_MS));
        ULONG elapsed_ms = example_ticks_to_ms(example_ticks_elapsed(t0, tx_time_get()));

        /* 注意：ThreadX 没有单独的 TX_TIMEOUT，队列发送超时仍返回 TX_QUEUE_FULL。 */
        EXAMPLE_CHECK_STATUS(status, TX_QUEUE_FULL);
        EXAMPLE_LOG_WARN(TAG, "round=%lu send timed out (%s) after %lu ms", round,
                         example_tx_status_str(status), elapsed_ms);

        /* 通知接收线程已验证发送超时，随后在 40 ms 后补发一条恢复消息。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_done_phase_sem));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(40u)));

        ULONG recovery = round * 10u + 5u;
        EXAMPLE_CHECK(tx_queue_send(&g_queue, &recovery, example_ms_to_ticks(200u)));
    }
}

/** @brief 接收线程：先演示空队列超时返回 TX_QUEUE_EMPTY，再配合验证发送超时与超时窗口内收包。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void receiver_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    for (;;)
    {
        ULONG msg = 0u;
        ++round;

        /* 阶段 1：队列为空时带 150 ms 超时等待，超时后返回 TX_QUEUE_EMPTY。 */
        ULONG t0 = tx_time_get();
        UINT status = tx_queue_receive(&g_queue, &msg, example_ms_to_ticks(RECV_TIMEOUT_MS));
        ULONG elapsed_ms = example_ticks_to_ms(example_ticks_elapsed(t0, tx_time_get()));
        EXAMPLE_CHECK_STATUS(status, TX_QUEUE_EMPTY);
        EXAMPLE_LOG_WARN(TAG, "round=%lu recv timed out (%s) after %lu ms", round,
                         example_tx_status_str(status), elapsed_ms);

        /* 阶段 2：触发发送线程执行满队列超时测试，并等待其完成。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_send_phase_sem));
        EXAMPLE_CHECK(tx_semaphore_get(&g_done_phase_sem, TX_WAIT_FOREVER));

        /* 排空队列中原有的 2 条消息。 */
        for (ULONG i = 0u; i < QUEUE_CAPACITY; ++i)
        {
            EXAMPLE_CHECK(tx_queue_receive(&g_queue, &msg, example_ms_to_ticks(200u)));
            EXAMPLE_ASSERT(msg == round * 10u + i);
        }

        /* 阶段 3：在 200 ms 超时窗口内成功收到 40 ms 后到达的恢复消息。 */
        t0 = tx_time_get();
        EXAMPLE_CHECK(tx_queue_receive(&g_queue, &msg, example_ms_to_ticks(200u)));
        elapsed_ms = example_ticks_to_ms(example_ticks_elapsed(t0, tx_time_get()));
        EXAMPLE_ASSERT(msg == round * 10u + 5u);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu recovered msg=%lu in %lu ms", round, msg, elapsed_ms);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(250u)));
    }
}

/** @brief 创建队列、同步信号量及收发线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_queue_create(&g_queue, "tmo_queue", TX_1_ULONG, g_queue_storage,
                                  sizeof(g_queue_storage));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_semaphore_create(&g_send_phase_sem, "send_phase", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_semaphore_create(&g_done_phase_sem, "done_phase", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_receiver_thread, "q_recv_tmo", receiver_thread_entry, 0u,
                              g_receiver_stack, sizeof(g_receiver_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_sender_thread, "q_send_tmo", sender_thread_entry, 0u, g_sender_stack,
                            sizeof(g_sender_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
