/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 抢占式调度示例：低优先级线程处于 CPU 计算过程中，高优先级线程休眠到期就绪后
 *        立即抢占 CPU，执行完毕再无缝恢复低优先级线程继续运行。
 */
#include "tx_example_common.h"

#define TAG "TX_PREEMPT"

static TX_THREAD g_high_thread;
static TX_THREAD g_low_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_high_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_low_stack[TX_EX_STACK_SMALL];

static TX_SEMAPHORE g_arm_sem;

static volatile UINT g_low_in_work = 0u;
static volatile ULONG g_low_work_iters = 0u;
static volatile ULONG g_preempt_count = 0u;
static volatile ULONG g_preempt_at_iter = 0u;

/** @brief 高优先级线程：收到武装信号后短暂休眠，到期立即抢占正在计算的低优先级线程。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void high_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        /* 等待低优先级线程发起本轮演示。 */
        EXAMPLE_CHECK(tx_semaphore_get(&g_arm_sem, TX_WAIT_FOREVER));

        /* 休眠 40 ms，让低优先级线程先进入 120 ms 的 CPU 密集计算区间。 */
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(40u)));

        /* 到期唤醒时应直接打断正在执行中的低优先级线程，而非等其计算结束。 */
        EXAMPLE_ASSERT(g_low_in_work == 1u);
        g_preempt_at_iter = g_low_work_iters;
        g_preempt_count++;
        EXAMPLE_LOG_INFO(TAG, "HIGH preempted LOW mid-work! count=%lu low_iter=%lu tick=%lu",
                         g_preempt_count, g_preempt_at_iter, tx_time_get());
    }
}

/** @brief 低优先级线程：执行持续 120 ms 的 CPU 密集计算，被高优先级线程中途抢占后继续完成。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void low_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    const ULONG work_ticks = example_ms_to_ticks(120u);
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "preemptive scheduling demo started");
    for (;;)
    {
        ++round;
        g_low_work_iters = 0u;
        ULONG prev_preempts = g_preempt_count;

        /* 通知高优先级线程开始 40 ms 倒计时；此处高优先级线程立即进入休眠，CPU 很快回到本线程。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_arm_sem));

        /* 模拟一段连续 120 ms 的 CPU 计算任务（非同步轮询，仅用于展示运行中被异步抢占）。 */
        g_low_in_work = 1u;
        ULONG start_tick = tx_time_get();
        while (example_ticks_elapsed(start_tick, tx_time_get()) < work_ticks)
        {
            g_low_work_iters++;
        }
        g_low_in_work = 0u;

        /* 确认在本线程持续占用 CPU 期间，高优先级线程确实在半途成功抢占并完成了执行。 */
        EXAMPLE_ASSERT(g_preempt_count == prev_preempts + 1u);
        EXAMPLE_ASSERT(g_preempt_at_iter < g_low_work_iters);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "LOW round=%lu finished total_iters=%lu (preempted_at=%lu)", round,
                         g_low_work_iters, g_preempt_at_iter);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(400u)));
    }
}

/** @brief 创建同步信号量与高、低优先级两个线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    UINT status = tx_semaphore_create(&g_arm_sem, "arm_sem", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_high_thread, "high", high_thread_entry, 0u, g_high_stack,
                              sizeof(g_high_stack), TX_EX_PRIO_HIGH, TX_EX_PRIO_HIGH,
                              TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_low_thread, "low", low_thread_entry, 0u, g_low_stack,
                            sizeof(g_low_stack), TX_EX_PRIO_LOW, TX_EX_PRIO_LOW, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
