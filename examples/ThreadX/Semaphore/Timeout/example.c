/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 信号量超时等待与恢复示例：交替模拟按时应答与延迟超时，演示有限超时返回
 *        TX_NO_INSTANCE 后的错误恢复与迟到过期令牌排空（drain）。
 */
#include "tx_example_common.h"

#define TAG "TX_SEM_TMO"
#define WAIT_TIMEOUT_MS 120u
#define FAST_RESP_MS 50u
#define SLOW_RESP_MS 220u

static TX_THREAD g_requester_thread;
static TX_THREAD g_responder_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_requester_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_responder_stack[TX_EX_STACK_SMALL];

static TX_SEMAPHORE g_req_sem;
static TX_SEMAPHORE g_ack_sem;
static TX_SEMAPHORE g_resp_done_sem;

static volatile ULONG g_resp_delay_ms = FAST_RESP_MS;

/** @brief 应答线程：模拟外设/远端节点按不同延迟返回 ACK 信号量。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void responder_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_req_sem, TX_WAIT_FOREVER));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(g_resp_delay_ms)));
        EXAMPLE_CHECK(tx_semaphore_put(&g_ack_sem));
        EXAMPLE_CHECK(tx_semaphore_put(&g_resp_done_sem));
    }
}

/** @brief 排空信号量中残留的迟到/过期令牌，防止下一轮请求误消费上一轮的超时应答。
 *  @param sem 待排空的信号量控制块。
 *  @return 排空丢弃的残留计数。
 */
static ULONG drain_stale_tokens(TX_SEMAPHORE *sem)
{
    ULONG drained = 0u;
    while (tx_semaphore_get(sem, TX_NO_WAIT) == TX_SUCCESS)
    {
        ++drained;
    }
    return drained;
}

/** @brief 请求线程：奇数轮在 120 ms 超时内按时收到应答；偶数轮故意超时并演示恢复排空。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void requester_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    const ULONG timeout_ticks = example_ms_to_ticks(WAIT_TIMEOUT_MS);
    ULONG round = 0u;
    ULONG ok_count = 0u;
    ULONG timeout_count = 0u;

    EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(30u)));
    EXAMPLE_LOG_INFO(TAG, "semaphore timeout demo started (timeout=%ums)",
                     (unsigned)WAIT_TIMEOUT_MS);

    for (;;)
    {
        ++round;

        /* 发起新请求前先排空任何历史残留令牌，保证本次等待与本次请求一一对应。 */
        (void)drain_stale_tokens(&g_ack_sem);

        /* 奇数轮模拟 50 ms 快速响应（成功），偶数轮模拟 220 ms 慢速响应（触发 120 ms 超时）。 */
        UINT expect_timeout = ((round % 2u) == 0u) ? 1u : 0u;
        g_resp_delay_ms = expect_timeout ? SLOW_RESP_MS : FAST_RESP_MS;

        ULONG start = tx_time_get();
        EXAMPLE_CHECK(tx_semaphore_put(&g_req_sem));
        UINT status = tx_semaphore_get(&g_ack_sem, timeout_ticks);
        ULONG elapsed = example_ticks_elapsed(start, tx_time_get());

        if (expect_timeout == 0u)
        {
            EXAMPLE_CHECK_STATUS(status, TX_SUCCESS);
            ++ok_count;
            EXAMPLE_CHECK(tx_semaphore_get(&g_resp_done_sem, TX_WAIT_FOREVER));
            EXAMPLE_LOG_INFO(TAG, "round=%lu ON-TIME status=%s wait=%lums ok=%lu tmo=%lu", round,
                             example_tx_status_str(status), example_ticks_to_ms(elapsed), ok_count,
                             timeout_count);
        }
        else
        {
            /* 信号量等待超时固定返回 TX_NO_INSTANCE（注意与互斥量的 TX_NOT_AVAILABLE 区分）。 */
            EXAMPLE_CHECK_STATUS(status, TX_NO_INSTANCE);
            EXAMPLE_ASSERT(elapsed >= example_ms_to_ticks(WAIT_TIMEOUT_MS - 10u));
            ++timeout_count;

            /* 等待迟到的应答到达后，演示用 TX_NO_WAIT 安全排空过期令牌完成恢复。 */
            EXAMPLE_CHECK(tx_semaphore_get(&g_resp_done_sem, TX_WAIT_FOREVER));
            ULONG drained = drain_stale_tokens(&g_ack_sem);
            EXAMPLE_ASSERT(drained == 1u);

            EXAMPLE_LOG_WARN(TAG,
                             "round=%lu TIMEOUT status=%s wait=%lums drained_stale=%lu tmo=%lu",
                             round, example_tx_status_str(status), example_ticks_to_ms(elapsed),
                             drained, timeout_count);
        }

        example_platform_heartbeat(round);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(250u)));
    }
}

/** @brief 创建请求/应答/完成三个信号量与请求/应答线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    UINT status = tx_semaphore_create(&g_req_sem, "req_sem", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_ack_sem, "ack_sem", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_resp_done_sem, "resp_done", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_requester_thread, "requester", requester_thread_entry, 0u,
                              g_requester_stack, sizeof(g_requester_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_responder_thread, "responder", responder_thread_entry, 0u,
                            g_responder_stack, sizeof(g_responder_stack), TX_EX_PRIO_MEDIUM,
                            TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
}
