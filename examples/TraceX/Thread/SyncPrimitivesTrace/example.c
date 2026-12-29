/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief TraceX 同步原语综合事件追踪示例：同时捕获信号量、互斥量与消息队列的协同交互。
 */
#include "tracex_example_common.h"

#define TAG "TRX_SYNC"

#define USER_EVT_SYNC_ITEM (TX_TRACE_USER_EVENT_START + 50u)

typedef struct
{
    ULONG seq;
    ULONG value;
} sync_item_t;

static _Alignas(4) UCHAR g_trace_buffer[TRACEX_EX_BURST_SIZE];

static TX_THREAD g_ctrl_thread;
static TX_THREAD g_prod_thread;
static TX_THREAD g_cons_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_ctrl_stack[TRACEX_EX_STACK_MEDIUM];
static EXAMPLE_STACK_ALIGN UCHAR g_prod_stack[TRACEX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_cons_stack[TRACEX_EX_STACK_SMALL];

static TX_SEMAPHORE g_start_batch_sem;
static TX_SEMAPHORE g_item_ready_sem;
static TX_SEMAPHORE g_batch_done_sem;
static TX_MUTEX g_shared_mutex;
static TX_QUEUE g_item_queue;
static ULONG g_item_queue_buf[4 * 2];

static ULONG g_shared_sum = 0u;
static ULONG g_shared_count = 0u;

/** @brief 生产者线程：持互斥量更新共享统计 -> 入队消息 -> 释放信号量通知消费者。
 *  @param thread_input 线程参数（未使用）。
 */
static void prod_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG seq = 0u;

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_start_batch_sem, TX_WAIT_FOREVER));

        for (UINT i = 0u; i < 4u; ++i)
        {
            ++seq;
            sync_item_t item;
            item.seq = seq;
            item.value = seq * 10u;

            EXAMPLE_CHECK(tx_mutex_get(&g_shared_mutex, TX_WAIT_FOREVER));
            g_shared_sum += item.value;
            ++g_shared_count;
            EXAMPLE_CHECK(tx_mutex_put(&g_shared_mutex));

            EXAMPLE_CHECK(tx_queue_send(&g_item_queue, &item, TX_WAIT_FOREVER));
            EXAMPLE_CHECK(tx_semaphore_put(&g_item_ready_sem));
        }
    }
}

/** @brief 消费者线程：等待信号量 -> 接收队列消息 -> 持互斥量校验共享累计值。
 *  @param thread_input 线程参数（未使用）。
 */
static void cons_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    for (;;)
    {
        for (UINT i = 0u; i < 4u; ++i)
        {
            EXAMPLE_CHECK(tx_semaphore_get(&g_item_ready_sem, TX_WAIT_FOREVER));

            sync_item_t item;
            EXAMPLE_CHECK(tx_queue_receive(&g_item_queue, &item, TX_WAIT_FOREVER));

            EXAMPLE_CHECK(tx_mutex_get(&g_shared_mutex, TX_WAIT_FOREVER));
            ULONG cur_sum = g_shared_sum;
            ULONG cur_cnt = g_shared_count;
            EXAMPLE_CHECK(tx_mutex_put(&g_shared_mutex));

            EXAMPLE_ASSERT(item.seq == cur_cnt && item.value == item.seq * 10u);
            EXAMPLE_CHECK(tx_trace_user_event_insert(USER_EVT_SYNC_ITEM, item.seq, item.value,
                                                     cur_cnt, cur_sum));
        }
        EXAMPLE_CHECK(tx_semaphore_put(&g_batch_done_sem));
    }
}

/** @brief 协调线程：启动追踪 -> 触发一轮多原语协作 -> 停止追踪并统计三类事件数量。
 *  @param thread_input 线程参数（未使用）。
 */
static void ctrl_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "sync primitives (sem + mutex + queue) trace demo started");
    for (;;)
    {
        ++round;

        UINT status = tx_trace_enable(g_trace_buffer, sizeof(g_trace_buffer), TRACEX_EX_OBJ_COUNT);
        if (status == TX_NOT_DONE)
        {
            EXAMPLE_CHECK(tx_trace_disable());
            status = tx_trace_enable(g_trace_buffer, sizeof(g_trace_buffer), TRACEX_EX_OBJ_COUNT);
        }
        EXAMPLE_CHECK(status);

        EXAMPLE_CHECK(tx_semaphore_put(&g_start_batch_sem));
        EXAMPLE_CHECK(tx_semaphore_get(&g_batch_done_sem, TX_WAIT_FOREVER));

        EXAMPLE_CHECK(tx_trace_disable());

        ULONG sem_ev = tracex_example_count_range(g_trace_buffer, sizeof(g_trace_buffer), 80u, 89u);
        ULONG mtx_ev = tracex_example_count_range(g_trace_buffer, sizeof(g_trace_buffer), 50u, 57u);
        ULONG q_ev = tracex_example_count_range(g_trace_buffer, sizeof(g_trace_buffer), 60u, 70u);

        EXAMPLE_ASSERT(sem_ev >= 10u && mtx_ev == 16u && q_ev == 8u);
        EXAMPLE_ASSERT(tracex_example_count_event(g_trace_buffer, sizeof(g_trace_buffer),
                                                  USER_EVT_SYNC_ITEM) == 4u);
        EXAMPLE_ASSERT(g_shared_count == round * 4u);
        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu events(sem=%lu mutex=%lu queue=%lu) total_items=%lu",
                         round, sem_ev, mtx_ev, q_ev, g_shared_count);
        tracex_example_log_summary(TAG, g_trace_buffer, sizeof(g_trace_buffer));

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1200u)));
    }
}

/** @brief 创建信号量、互斥量、队列及协调/生产/消费线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    EXAMPLE_CHECK(tx_semaphore_create(&g_start_batch_sem, "st_batch", 0u));
    EXAMPLE_CHECK(tx_semaphore_create(&g_item_ready_sem, "it_ready", 0u));
    EXAMPLE_CHECK(tx_semaphore_create(&g_batch_done_sem, "bt_done", 0u));
    EXAMPLE_CHECK(tx_mutex_create(&g_shared_mutex, "sh_mtx", TX_INHERIT));
    EXAMPLE_CHECK(tx_queue_create(&g_item_queue, "item_q", TX_2_ULONG, g_item_queue_buf,
                                  sizeof(g_item_queue_buf)));

    EXAMPLE_CHECK(tx_thread_create(&g_ctrl_thread, "trx_ctrl", ctrl_thread_entry, 0u, g_ctrl_stack,
                                   sizeof(g_ctrl_stack), TRACEX_PRIO_HIGHEST, TRACEX_PRIO_HIGHEST,
                                   TX_NO_TIME_SLICE, TX_AUTO_START));
    EXAMPLE_CHECK(tx_thread_create(&g_cons_thread, "cons_t", cons_thread_entry, 0u, g_cons_stack,
                                   sizeof(g_cons_stack), TRACEX_PRIO_HIGH, TRACEX_PRIO_HIGH,
                                   TX_NO_TIME_SLICE, TX_AUTO_START));
    return tx_thread_create(&g_prod_thread, "prod_t", prod_thread_entry, 0u, g_prod_stack,
                            sizeof(g_prod_stack), TRACEX_PRIO_MEDIUM, TRACEX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
