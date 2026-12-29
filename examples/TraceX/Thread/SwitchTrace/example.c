/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief TraceX 多线程切换与调度序列分析示例：捕获高优先级抢占、同优先级让出与休眠唤醒轨迹。
 */
#include "tracex_example_common.h"

#define TAG "TRX_SW"

#define USER_EVT_SW_BEGIN (TX_TRACE_USER_EVENT_START + 30u)
#define USER_EVT_SW_END (TX_TRACE_USER_EVENT_START + 31u)

#if defined(WCH_RAM_KB) && (WCH_RAM_KB < 32)
#define SW_TRACE_BYTES TRACEX_EX_BURST_SIZE
#define SW_WINDOW_MS 6u
#define SW_IDLE_MS 1u
#else
#define SW_TRACE_BYTES 8192u
#define SW_WINDOW_MS 25u
#define SW_IDLE_MS 20u
#endif
static _Alignas(4) UCHAR g_trace_buffer[SW_TRACE_BYTES];

static TX_THREAD g_ctrl_thread;
static TX_THREAD g_fast_thread;
static TX_THREAD g_peer_a_thread;
static TX_THREAD g_peer_b_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_ctrl_stack[TRACEX_EX_STACK_MEDIUM];
static EXAMPLE_STACK_ALIGN UCHAR g_fast_stack[TRACEX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_peer_a_stack[TRACEX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_peer_b_stack[TRACEX_EX_STACK_SMALL];

static volatile UINT g_window_active = 0u;
static volatile ULONG g_fast_runs = 0u;
static volatile ULONG g_peer_a_runs = 0u;
static volatile ULONG g_peer_b_runs = 0u;

/** @brief 高优先级周期线程：窗口开启期间每 6 ms 抢占一次同优先级后台线程。
 *  @param thread_input 线程参数（未使用）。
 */
static void fast_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    for (;;)
    {
        if (g_window_active != 0u)
        {
            ++g_fast_runs;
            EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(6u)));
        }
        else
        {
            EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(SW_IDLE_MS)));
        }
    }
}

/** @brief 中优先级线程 A：与线程 B 同优先级，交替调用 tx_thread_relinquish() 展示协作切换。
 *  @param thread_input 线程参数（未使用）。
 */
static void peer_a_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    for (;;)
    {
        if (g_window_active != 0u)
        {
            ++g_peer_a_runs;
            tx_thread_relinquish();
            EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(5u)));
        }
        else
        {
            EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(SW_IDLE_MS)));
        }
    }
}

/** @brief 中优先级线程 B：与线程 A 配合演示同优先级轮转切换与睡眠。
 *  @param thread_input 线程参数（未使用）。
 */
static void peer_b_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    for (;;)
    {
        if (g_window_active != 0u)
        {
            ++g_peer_b_runs;
            tx_thread_relinquish();
            EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(5u)));
        }
        else
        {
            EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(SW_IDLE_MS)));
        }
    }
}

/** @brief 协调线程：按目标容量选择抓取窗口，停用后核对起止标记并统计切换事件。
 *  @param thread_input 线程参数（未使用）。
 */
static void ctrl_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "thread switch trace demo started");
    for (;;)
    {
        ++round;
        g_fast_runs = 0u;
        g_peer_a_runs = 0u;
        g_peer_b_runs = 0u;

        UINT status = tx_trace_enable(g_trace_buffer, sizeof(g_trace_buffer), TRACEX_EX_OBJ_COUNT);
        if (status == TX_NOT_DONE)
        {
            EXAMPLE_CHECK(tx_trace_disable());
            status = tx_trace_enable(g_trace_buffer, sizeof(g_trace_buffer), TRACEX_EX_OBJ_COUNT);
        }
        EXAMPLE_CHECK(status);

        EXAMPLE_CHECK(tx_trace_user_event_insert(USER_EVT_SW_BEGIN, round, 0u, 0u, 0u));
        g_window_active = 1u;
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(SW_WINDOW_MS)));
        g_window_active = 0u;
        EXAMPLE_CHECK(tx_trace_user_event_insert(USER_EVT_SW_END, round, g_fast_runs, g_peer_a_runs,
                                                 g_peer_b_runs));
        EXAMPLE_CHECK(tx_trace_disable());

        ULONG resumes = tracex_example_count_event(g_trace_buffer, sizeof(g_trace_buffer),
                                                   TX_TRACE_THREAD_RESUME);
        ULONG suspends = tracex_example_count_event(g_trace_buffer, sizeof(g_trace_buffer),
                                                    TX_TRACE_THREAD_SUSPEND);
        ULONG sleeps = tracex_example_count_event(g_trace_buffer, sizeof(g_trace_buffer),
                                                  TX_TRACE_THREAD_SLEEP);
        ULONG rels = tracex_example_count_event(g_trace_buffer, sizeof(g_trace_buffer),
                                                TX_TRACE_THREAD_RELINQUISH);

        EXAMPLE_ASSERT(tracex_example_count_field(g_trace_buffer, sizeof(g_trace_buffer),
                                                  USER_EVT_SW_BEGIN, 1u, round) == 1u);
        EXAMPLE_ASSERT(tracex_example_count_field(g_trace_buffer, sizeof(g_trace_buffer),
                                                  USER_EVT_SW_END, 1u, round) == 1u);
        EXAMPLE_ASSERT(g_fast_runs > 0u && g_peer_a_runs > 0u && g_peer_b_runs > 0u);
        EXAMPLE_ASSERT(resumes > 0u && suspends > 0u && sleeps > 0u && rels > 0u);
        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(
            TAG, "round=%lu runs(fast=%lu a=%lu b=%lu) ev(res=%lu susp=%lu slp=%lu rel=%lu)", round,
            g_fast_runs, g_peer_a_runs, g_peer_b_runs, resumes, suspends, sleeps, rels);
        tracex_example_log_summary(TAG, g_trace_buffer, sizeof(g_trace_buffer));

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1200u)));
    }
}

/** @brief 创建控制线程、高优先级线程以及一对同优先级协作线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    EXAMPLE_CHECK(tx_thread_create(&g_ctrl_thread, "trx_ctrl", ctrl_thread_entry, 0u, g_ctrl_stack,
                                   sizeof(g_ctrl_stack), TRACEX_PRIO_HIGHEST, TRACEX_PRIO_HIGHEST,
                                   TX_NO_TIME_SLICE, TX_AUTO_START));
    EXAMPLE_CHECK(tx_thread_create(&g_fast_thread, "fast_t", fast_thread_entry, 0u, g_fast_stack,
                                   sizeof(g_fast_stack), TRACEX_PRIO_HIGH, TRACEX_PRIO_HIGH,
                                   TX_NO_TIME_SLICE, TX_AUTO_START));
    EXAMPLE_CHECK(tx_thread_create(&g_peer_a_thread, "peer_a", peer_a_entry, 0u, g_peer_a_stack,
                                   sizeof(g_peer_a_stack), TRACEX_PRIO_MEDIUM, TRACEX_PRIO_MEDIUM,
                                   5u, TX_AUTO_START));
    return tx_thread_create(&g_peer_b_thread, "peer_b", peer_b_entry, 0u, g_peer_b_stack,
                            sizeof(g_peer_b_stack), TRACEX_PRIO_MEDIUM, TRACEX_PRIO_MEDIUM, 5u,
                            TX_AUTO_START);
}
