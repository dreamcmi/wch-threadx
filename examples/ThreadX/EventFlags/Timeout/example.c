/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 事件标志组超时等待示例：演示等待超时返回 TX_NO_EVENTS 及正常按时唤醒的交替处理。
 */
#include "tx_example_common.h"

#define TAG "TX_EF_TMO"

#define EVT_REQ (1UL << 0)
#define EVT_ACK (1UL << 1)
#define ACK_TIMEOUT_MS 150u

static TX_EVENT_FLAGS_GROUP g_events;

static TX_THREAD g_waiter_thread;
static TX_THREAD g_responder_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_waiter_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_responder_stack[TX_EX_STACK_SMALL];

/** @brief 应答线程：偶数轮 50 ms 内快速回复 EVT_ACK，奇数轮模拟远端丢包不回复以触发超时。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void responder_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG req_seq = 0u;

    for (;;)
    {
        ULONG actual = 0u;
        EXAMPLE_CHECK(
            tx_event_flags_get(&g_events, EVT_REQ, TX_OR_CLEAR, &actual, TX_WAIT_FOREVER));
        ++req_seq;

        if ((req_seq & 1u) == 0u)
        {
            /* 偶数轮：50 ms 后置位 EVT_ACK，处于等待方的 150 ms 超时窗口内。 */
            EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(50u)));
            EXAMPLE_CHECK(tx_event_flags_set(&g_events, EVT_ACK, TX_OR));
        }
        else
        {
            /* 奇数轮：刻意不应答，模拟外设无响应，使等待线程经历完整超时周期。 */
            EXAMPLE_LOG_WARN(TAG, "req=%lu simulated no-response", req_seq);
        }
    }
}

/** @brief 等待线程（高优先级）：发起请求后带 150 ms 超时等待 EVT_ACK，区分成功与 TX_NO_EVENTS。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void waiter_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG cycle = 0u;
    ULONG ok_cnt = 0u;
    ULONG timeout_cnt = 0u;

    for (;;)
    {
        ULONG actual = 0u;
        ++cycle;

        /* 发起新一轮请求前先确保清除任何历史残留 EVT_ACK，再触发应答线程。 */
        EXAMPLE_CHECK(tx_event_flags_set(&g_events, ~EVT_ACK, TX_AND));
        EXAMPLE_CHECK(tx_event_flags_set(&g_events, EVT_REQ, TX_OR));

        ULONG t0 = tx_time_get();
        UINT status = tx_event_flags_get(&g_events, EVT_ACK, TX_OR_CLEAR, &actual,
                                         example_ms_to_ticks(ACK_TIMEOUT_MS));
        ULONG elapsed_ms = example_ticks_to_ms(example_ticks_elapsed(t0, tx_time_get()));

        if ((cycle & 1u) != 0u)
        {
            /* 奇数轮必定超时，ThreadX 事件标志组等待超时返回 TX_NO_EVENTS。 */
            EXAMPLE_CHECK_STATUS(status, TX_NO_EVENTS);
            ++timeout_cnt;
            EXAMPLE_LOG_WARN(TAG, "cycle=%lu wait timed out (%s) in %lu ms (timeouts=%lu)", cycle,
                             example_tx_status_str(status), elapsed_ms, timeout_cnt);
        }
        else
        {
            EXAMPLE_CHECK_STATUS(status, TX_SUCCESS);
            EXAMPLE_ASSERT((actual & EVT_ACK) != 0u);
            ++ok_cnt;
            EXAMPLE_LOG_INFO(TAG, "cycle=%lu got EVT_ACK in %lu ms (ok=%lu)", cycle, elapsed_ms,
                             ok_cnt);
        }

        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(250u)));
    }
}

/** @brief 创建事件标志组及等待/应答线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_event_flags_create(&g_events, "tmo_events");
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_waiter_thread, "ef_tmo_wait", waiter_thread_entry, 0u,
                              g_waiter_stack, sizeof(g_waiter_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_responder_thread, "ef_tmo_resp", responder_thread_entry, 0u,
                            g_responder_stack, sizeof(g_responder_stack), TX_EX_PRIO_MEDIUM,
                            TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
}
