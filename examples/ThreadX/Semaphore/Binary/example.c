/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 二值信号量示例：利用 tx_semaphore_ceiling_put(&sem, 1) 将计数信号量上限钳位
 *        在 1，实现事件合并型二值信号量（连续多次触发仅保留 1 次待消费通知）。
 */
#include "tx_example_common.h"

#define TAG "TX_SEM_BIN"
#define BURST_PUTS 3u

static TX_THREAD g_producer_thread;
static TX_THREAD g_consumer_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_producer_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_consumer_stack[TX_EX_STACK_SMALL];

/* ThreadX 没有独立的二值信号量类型，而是通过初始值 0/1 配合 ceiling=1 严格保持二值语义。 */
static TX_SEMAPHORE g_bin_sem;
static TX_SEMAPHORE g_round_sem;

static volatile ULONG g_clamped_total = 0u;
static volatile ULONG g_consumed_total = 0u;

/** @brief 突发生产者线程：每轮连续执行 3 次 ceiling=1 的释放，演示第 2/3 次返回
 * TX_CEILING_EXCEEDED。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void producer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG burst = 0u;

    EXAMPLE_LOG_INFO(TAG, "binary semaphore (ceiling=1) demo started");
    for (;;)
    {
        /* 等待消费者发出下一轮同步信号，确保突发期间消费者尚未挂起在 g_bin_sem 上。 */
        EXAMPLE_CHECK(tx_semaphore_get(&g_round_sem, TX_WAIT_FOREVER));
        ++burst;

        UINT ok_puts = 0u;
        UINT clamped_puts = 0u;

        for (UINT i = 0u; i < BURST_PUTS; ++i)
        {
            /* 上限传 1：当计数值已为 1 且无等待线程时返回 TX_CEILING_EXCEEDED，不再递增。 */
            UINT status = tx_semaphore_ceiling_put(&g_bin_sem, 1u);
            if (status == TX_SUCCESS)
            {
                ++ok_puts;
            }
            else
            {
                EXAMPLE_CHECK_STATUS(status, TX_CEILING_EXCEEDED);
                ++clamped_puts;
                g_clamped_total++;
            }
        }

        ULONG cur_val = 0u;
        EXAMPLE_CHECK(
            tx_semaphore_info_get(&g_bin_sem, TX_NULL, &cur_val, TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(ok_puts == 1u);
        EXAMPLE_ASSERT(clamped_puts == BURST_PUTS - 1u);
        EXAMPLE_ASSERT(cur_val == 1u);

        EXAMPLE_LOG_INFO(TAG, "burst=%lu puts=%u ok=%u clamped=%u sem_val=%lu", burst,
                         (unsigned)BURST_PUTS, ok_puts, clamped_puts, cur_val);
    }
}

/** @brief 消费者线程：阻塞获取被合并后的单次二值信号量，验证消费后计数归 0。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void consumer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        /* 消费被钳位为 1 的唯一事件令牌。 */
        EXAMPLE_CHECK(tx_semaphore_get(&g_bin_sem, TX_WAIT_FOREVER));

        ULONG cur_val = 0u;
        EXAMPLE_CHECK(
            tx_semaphore_info_get(&g_bin_sem, TX_NULL, &cur_val, TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(cur_val == 0u);

        g_consumed_total++;
        example_platform_heartbeat(g_consumed_total);
        EXAMPLE_LOG_INFO(TAG, "consumed=%lu sem_val=%lu total_clamped=%lu", g_consumed_total,
                         cur_val, g_clamped_total);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(400u)));
        /* 通知高优先级生产者发起下一轮突发释放（put 内会立即切往生产者）。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_round_sem));
    }
}

/** @brief 创建二值信号量（初值 0）、轮次同步信号量与生产/消费线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    UINT status = tx_semaphore_create(&g_bin_sem, "bin_sem", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_semaphore_create(&g_round_sem, "round_sem", 1u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_producer_thread, "producer", producer_thread_entry, 0u,
                              g_producer_stack, sizeof(g_producer_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_consumer_thread, "consumer", consumer_thread_entry, 0u,
                            g_consumer_stack, sizeof(g_consumer_stack), TX_EX_PRIO_MEDIUM,
                            TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
}
