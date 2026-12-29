/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief TraceX 事件过滤与恢复示例：演示 tx_trace_event_filter() 与 tx_trace_event_unfilter()
 *        按事件类别精准屏蔽高频噪声事件以延长有效追踪窗口。
 */
#include "tracex_example_common.h"

#define TAG "TRX_FLT"

static _Alignas(4) UCHAR g_trace_buffer[TRACEX_EX_BUFFER_SIZE];

static TX_THREAD g_ctrl_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_ctrl_stack[TRACEX_EX_STACK_MEDIUM];
static TX_SEMAPHORE g_sem;
static TX_QUEUE g_queue;
static ULONG g_queue_buf[4];

/** @brief 统一产生一批固定组合的内核事件：信号量、队列与系统时间读取。 */
static void run_mixed_kernel_ops(ULONG seed)
{
    for (UINT i = 0u; i < 4u; ++i)
    {
        ULONG val = seed + i;
        ULONG recv = 0u;
        EXAMPLE_CHECK(tx_semaphore_put(&g_sem));
        EXAMPLE_CHECK(tx_semaphore_get(&g_sem, TX_NO_WAIT));
        EXAMPLE_CHECK(tx_queue_send(&g_queue, &val, TX_NO_WAIT));
        EXAMPLE_CHECK(tx_queue_receive(&g_queue, &recv, TX_NO_WAIT));
        (void)tx_time_get();
    }
}

/** @brief 启停追踪并保证缓冲区以干净状态重新开始采集。 */
static void restart_clean_trace(void)
{
    UINT status = tx_trace_enable(g_trace_buffer, sizeof(g_trace_buffer), TRACEX_EX_OBJ_COUNT);
    if (status == TX_NOT_DONE)
    {
        EXAMPLE_CHECK(tx_trace_disable());
        status = tx_trace_enable(g_trace_buffer, sizeof(g_trace_buffer), TRACEX_EX_OBJ_COUNT);
    }
    EXAMPLE_CHECK(status);
}

/** @brief 三阶段对照验证：全开 -> 屏蔽信号量与时间事件 -> 解除屏蔽恢复采集。
 *  @param thread_input 线程参数（未使用）。
 */
static void ctrl_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "event filter / unfilter verification started");
    for (;;)
    {
        ++round;

        /* 阶段 1：默认不过滤，所有类别事件均应被记录。 */
        restart_clean_trace();
        run_mixed_kernel_ops(round * 100u);
        EXAMPLE_CHECK(tx_trace_disable());

        ULONG p1_sem = tracex_example_count_range(g_trace_buffer, sizeof(g_trace_buffer), 80u, 89u);
        ULONG p1_q = tracex_example_count_range(g_trace_buffer, sizeof(g_trace_buffer), 60u, 70u);
        ULONG p1_time =
            tracex_example_count_event(g_trace_buffer, sizeof(g_trace_buffer), TX_TRACE_TIME_GET);
        EXAMPLE_ASSERT(p1_sem >= 8u && p1_q >= 8u && p1_time >= 4u);

        /* 阶段 2：屏蔽信号量事件与时间查询事件，仅保留队列等其余事件。 */
        restart_clean_trace();
        EXAMPLE_CHECK(tx_trace_event_filter(TX_TRACE_SEMAPHORE_EVENTS | TX_TRACE_TIME_EVENTS));
        run_mixed_kernel_ops(round * 100u + 10u);
        EXAMPLE_CHECK(tx_trace_disable());

        ULONG p2_sem = tracex_example_count_range(g_trace_buffer, sizeof(g_trace_buffer), 80u, 89u);
        ULONG p2_q = tracex_example_count_range(g_trace_buffer, sizeof(g_trace_buffer), 60u, 70u);
        ULONG p2_time =
            tracex_example_count_event(g_trace_buffer, sizeof(g_trace_buffer), TX_TRACE_TIME_GET);
        EXAMPLE_ASSERT(p2_sem == 0u && p2_time == 0u && p2_q >= 8u);

        /* 阶段 3：继续使用同一套事件，但先过滤再通过 tx_trace_event_unfilter() 恢复信号量事件。 */
        restart_clean_trace();
        EXAMPLE_CHECK(tx_trace_event_filter(TX_TRACE_SEMAPHORE_EVENTS | TX_TRACE_TIME_EVENTS));
        EXAMPLE_CHECK(tx_trace_event_unfilter(TX_TRACE_SEMAPHORE_EVENTS));
        run_mixed_kernel_ops(round * 100u + 20u);
        EXAMPLE_CHECK(tx_trace_disable());

        ULONG p3_sem = tracex_example_count_range(g_trace_buffer, sizeof(g_trace_buffer), 80u, 89u);
        ULONG p3_q = tracex_example_count_range(g_trace_buffer, sizeof(g_trace_buffer), 60u, 70u);
        ULONG p3_time =
            tracex_example_count_event(g_trace_buffer, sizeof(g_trace_buffer), TX_TRACE_TIME_GET);
        EXAMPLE_ASSERT(p3_sem >= 8u && p3_q >= 8u && p3_time == 0u);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu P1(all): sem=%lu q=%lu time=%lu", round, p1_sem, p1_q,
                         p1_time);
        EXAMPLE_LOG_INFO(TAG, "round=%lu P2(flt): sem=%lu q=%lu time=%lu", round, p2_sem, p2_q,
                         p2_time);
        EXAMPLE_LOG_INFO(TAG, "round=%lu P3(unf): sem=%lu q=%lu time=%lu", round, p3_sem, p3_q,
                         p3_time);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 创建测试用信号量、队列与过滤验证线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    EXAMPLE_CHECK(tx_semaphore_create(&g_sem, "flt_sem", 0u));
    EXAMPLE_CHECK(tx_queue_create(&g_queue, "flt_q", TX_1_ULONG, g_queue_buf, sizeof(g_queue_buf)));
    return tx_thread_create(&g_ctrl_thread, "trx_flt", ctrl_thread_entry, 0u, g_ctrl_stack,
                            sizeof(g_ctrl_stack), TRACEX_PRIO_MEDIUM, TRACEX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
