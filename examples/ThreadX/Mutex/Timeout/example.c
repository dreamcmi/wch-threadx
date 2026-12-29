/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 互斥量超时等待示例：交替模拟短持锁（超时内成功获取）与长持锁（等待超时返回
 *        TX_NOT_AVAILABLE），演示安全的降级处理流程。
 */
#include "tx_example_common.h"

#define TAG "TX_MTX_TMO"
#define LOCK_TIMEOUT_MS 120u
#define SHORT_HOLD_MS 50u
#define LONG_HOLD_MS 220u

static TX_THREAD g_requester_thread;
static TX_THREAD g_holder_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_requester_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_holder_stack[TX_EX_STACK_SMALL];

static TX_MUTEX g_resource_mutex;
static TX_SEMAPHORE g_hold_go_sem;
static TX_SEMAPHORE g_locked_sem;
static TX_SEMAPHORE g_hold_done_sem;

static volatile ULONG g_hold_ms = SHORT_HOLD_MS;

/** @brief 持锁线程：收到通知后加锁并按 g_hold_ms 持有指定时长后释放。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void holder_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_hold_go_sem, TX_WAIT_FOREVER));

        EXAMPLE_CHECK(tx_mutex_get(&g_resource_mutex, TX_WAIT_FOREVER));
        /* 通知请求线程“锁已被持有”，再休眠模拟访问慢速外设。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_locked_sem));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(g_hold_ms)));
        EXAMPLE_CHECK(tx_mutex_put(&g_resource_mutex));

        EXAMPLE_CHECK(tx_semaphore_put(&g_hold_done_sem));
    }
}

/** @brief 请求线程：固定使用 120 ms 超时尝试加锁，分别演示成功获取与 TX_NOT_AVAILABLE 降级。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void requester_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    const ULONG timeout_ticks = example_ms_to_ticks(LOCK_TIMEOUT_MS);
    ULONG round = 0u;
    ULONG acquired_cnt = 0u;
    ULONG timeout_cnt = 0u;

    EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(30u)));
    EXAMPLE_LOG_INFO(TAG, "mutex timeout demo started (timeout=%ums)", (unsigned)LOCK_TIMEOUT_MS);

    for (;;)
    {
        ++round;
        UINT expect_timeout = ((round % 2u) == 0u) ? 1u : 0u;
        g_hold_ms = expect_timeout ? LONG_HOLD_MS : SHORT_HOLD_MS;

        /* 触发持锁线程先占有 g_resource_mutex。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_hold_go_sem));
        EXAMPLE_CHECK(tx_semaphore_get(&g_locked_sem, TX_WAIT_FOREVER));

        /* 在限定 120 ms 内尝试获取互斥量，避免无限期卡死。 */
        ULONG start = tx_time_get();
        UINT status = tx_mutex_get(&g_resource_mutex, timeout_ticks);
        ULONG elapsed = example_ticks_elapsed(start, tx_time_get());

        if (expect_timeout == 0u)
        {
            EXAMPLE_CHECK_STATUS(status, TX_SUCCESS);
            ++acquired_cnt;
            /* 获取成功后必须释放互斥量。 */
            EXAMPLE_CHECK(tx_mutex_put(&g_resource_mutex));
            EXAMPLE_LOG_INFO(TAG, "round=%lu ACQUIRED status=%s wait=%lums ok=%lu tmo=%lu", round,
                             example_tx_status_str(status), example_ticks_to_ms(elapsed),
                             acquired_cnt, timeout_cnt);
        }
        else
        {
            /* 互斥量超时固定返回 TX_NOT_AVAILABLE（区别于信号量的 TX_NO_INSTANCE）；
               超时分支未持有锁，切勿误调用 tx_mutex_put()！ */
            EXAMPLE_CHECK_STATUS(status, TX_NOT_AVAILABLE);
            EXAMPLE_ASSERT(elapsed >= example_ms_to_ticks(LOCK_TIMEOUT_MS - 10u));
            ++timeout_cnt;
            EXAMPLE_LOG_WARN(TAG, "round=%lu TIMEOUT status=%s wait=%lums fallback_handled tmo=%lu",
                             round, example_tx_status_str(status), example_ticks_to_ms(elapsed),
                             timeout_cnt);
        }

        /* 等待持锁线程结束本轮演示，再进入下一轮。 */
        EXAMPLE_CHECK(tx_semaphore_get(&g_hold_done_sem, TX_WAIT_FOREVER));
        example_platform_heartbeat(round);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(250u)));
    }
}

/** @brief 创建互斥量、轮次同步信号量与请求/持锁两个线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    UINT status = tx_mutex_create(&g_resource_mutex, "res_mtx", TX_INHERIT);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_semaphore_create(&g_hold_go_sem, "hold_go", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_locked_sem, "locked_sem", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_hold_done_sem, "hold_done", 0u);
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

    return tx_thread_create(&g_holder_thread, "holder", holder_thread_entry, 0u, g_holder_stack,
                            sizeof(g_holder_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
