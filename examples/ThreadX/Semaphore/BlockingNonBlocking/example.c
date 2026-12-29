/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 信号量阻塞与非阻塞获取对比示例：依次演示空信号量 TX_NO_WAIT 立即返回
 *        TX_NO_INSTANCE、TX_WAIT_FOREVER 挂起等待以及有令牌时 TX_NO_WAIT 立即成功。
 */
#include "tx_example_common.h"

#define TAG "TX_SEM_BNB"

static TX_THREAD g_demo_thread;
static TX_THREAD g_feeder_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_demo_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_feeder_stack[TX_EX_STACK_SMALL];

static TX_SEMAPHORE g_target_sem;
static TX_SEMAPHORE g_req_sem;

static volatile ULONG g_feed_delay_ms = 0u;

/** @brief 供给线程：收到请求后按约定延时释放目标信号量，用于配合阻塞/非阻塞对比。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void feeder_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_req_sem, TX_WAIT_FOREVER));
        if (g_feed_delay_ms > 0u)
        {
            EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(g_feed_delay_ms)));
        }
        EXAMPLE_CHECK(tx_semaphore_put(&g_target_sem));
    }
}

/** @brief 对比演示线程：每轮依次验证 3 种典型获取路径的返回值与阻塞耗时。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void demo_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    /* 等待供给线程就绪并挂起在 g_req_sem 上。 */
    EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(30u)));
    EXAMPLE_LOG_INFO(TAG, "semaphore blocking vs non-blocking demo started");

    for (;;)
    {
        ++round;

        /* 场景 1：信号量为空时使用 TX_NO_WAIT -> 不挂起、立即返回 TX_NO_INSTANCE（0 ms）。 */
        ULONG t0 = tx_time_get();
        UINT st_empty = tx_semaphore_get(&g_target_sem, TX_NO_WAIT);
        ULONG dt_empty = example_ticks_elapsed(t0, tx_time_get());
        EXAMPLE_CHECK_STATUS(st_empty, TX_NO_INSTANCE);

        /* 场景 2：信号量为空时使用 TX_WAIT_FOREVER -> 挂起释放 CPU，120 ms 后被供给线程唤醒。 */
        g_feed_delay_ms = 120u;
        EXAMPLE_CHECK(tx_semaphore_put(&g_req_sem));
        ULONG t1 = tx_time_get();
        UINT st_block = tx_semaphore_get(&g_target_sem, TX_WAIT_FOREVER);
        ULONG dt_block = example_ticks_elapsed(t1, tx_time_get());
        EXAMPLE_CHECK_STATUS(st_block, TX_SUCCESS);
        EXAMPLE_ASSERT(dt_block >= example_ms_to_ticks(100u));

        /* 场景 3：先由供给线程预置 1 个令牌，再用 TX_NO_WAIT -> 零等待立即返回 TX_SUCCESS。 */
        g_feed_delay_ms = 0u;
        EXAMPLE_CHECK(tx_semaphore_put(&g_req_sem));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(20u)));
        ULONG t2 = tx_time_get();
        UINT st_ready = tx_semaphore_get(&g_target_sem, TX_NO_WAIT);
        ULONG dt_ready = example_ticks_elapsed(t2, tx_time_get());
        EXAMPLE_CHECK_STATUS(st_ready, TX_SUCCESS);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu empty+NW=%s(%lums) blk=%s(%lums) ready+NW=%s(%lums)",
                         round, example_tx_status_str(st_empty), example_ticks_to_ms(dt_empty),
                         example_tx_status_str(st_block), example_ticks_to_ms(dt_block),
                         example_tx_status_str(st_ready), example_ticks_to_ms(dt_ready));

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(350u)));
    }
}

/** @brief 创建目标信号量、请求信号量与演示/供给两个线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    UINT status = tx_semaphore_create(&g_target_sem, "target_sem", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_semaphore_create(&g_req_sem, "req_sem", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_demo_thread, "demo", demo_thread_entry, 0u, g_demo_stack,
                              sizeof(g_demo_stack), TX_EX_PRIO_HIGH, TX_EX_PRIO_HIGH,
                              TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_feeder_thread, "feeder", feeder_thread_entry, 0u, g_feeder_stack,
                            sizeof(g_feeder_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
