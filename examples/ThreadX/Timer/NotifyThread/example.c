/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 定时器通知线程示例：回调仅释放信号量，耗时处理延后到工作线程执行。
 */
#include "tx_example_common.h"

#define TAG "TX_TMR_NTF"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[TX_EX_STACK_SMALL];
static TX_TIMER g_trigger_timer;
static TX_SEMAPHORE g_work_sem;

static volatile ULONG g_timer_triggers = 0u;

/** @brief 定时器回调：保持极短执行路径，仅计数并释放信号量唤醒工作线程。
 *  @param input 定时器参数（未使用）。
 *  @details 兼容 TX_TIMER_PROCESS_IN_ISR 模式：严禁阻塞，也不应在此执行长计算或串口输出。
 */
static void trigger_timer_callback(ULONG input)
{
    EXAMPLE_UNUSED(input);
    ++g_timer_triggers;
    (void)tx_semaphore_put(&g_work_sem);
}

/** @brief 模拟一段轻量数据处理负载，计算确定性校验和。
 *  @param seed 输入种子（批次序号）。
 *  @return 累加混合结果。
 */
static ULONG run_deferred_workload(ULONG seed)
{
    ULONG acc = seed ^ 0x5A5AA5A5UL;
    for (ULONG i = 0u; i < 64u; ++i)
    {
        acc = (acc * 33u) ^ (i + seed);
    }
    return acc;
}

/** @brief 延迟工作线程：阻塞等待定时器信号量，在线程上下文完成业务处理与日志输出。
 *  @param thread_input 线程参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG processed = 0u;

    EXAMPLE_LOG_INFO(TAG, "deferred worker thread ready");
    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_work_sem, TX_WAIT_FOREVER));
        ++processed;

        ULONG start_cycle = example_platform_cycle_get();
        ULONG digest = run_deferred_workload(processed);
        ULONG work_us = example_cycles_to_us(start_cycle, example_platform_cycle_get());

        ULONG backlog = 0u;
        EXAMPLE_CHECK(
            tx_semaphore_info_get(&g_work_sem, TX_NULL, &backlog, TX_NULL, TX_NULL, TX_NULL));

        example_platform_heartbeat(processed);
        EXAMPLE_LOG_INFO(TAG, "job=%lu triggers=%lu backlog=%lu work=%lu us digest=0x%08lX",
                         processed, g_timer_triggers, backlog, work_us, digest);
    }
}

/** @brief 创建计数信号量、250 ms 周期定时器与延迟工作线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    const ULONG period_ticks = example_ms_to_ticks(250u);

    EXAMPLE_CHECK(tx_semaphore_create(&g_work_sem, "work_sem", 0u));
    EXAMPLE_CHECK(tx_timer_create(&g_trigger_timer, "notify_tmr", trigger_timer_callback, 0u,
                                  period_ticks, period_ticks, TX_AUTO_ACTIVATE));
    return tx_thread_create(&g_worker_thread, "worker", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
