/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 抢占阈值示例：演示 preempt_threshold 与 tx_thread_preemption_change 在保护临界
 *        阶段屏蔽中等优先级抢占的同时，仍允许高于阈值的紧急线程实时抢占。
 */
#include "tx_example_common.h"

#define TAG "TX_PREEMPT_TH"

static TX_THREAD g_urgent_thread;
static TX_THREAD g_medium_thread;
static TX_THREAD g_worker_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_urgent_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_medium_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[TX_EX_STACK_SMALL];

static TX_SEMAPHORE g_urgent_sem;
static TX_SEMAPHORE g_medium_sem;

static volatile UINT g_in_critical = 0u;
static volatile UINT g_urgent_hit_in_crit = 0u;
static volatile UINT g_medium_hit_in_crit = 0u;
static volatile ULONG g_medium_after_restore = 0u;

/** @brief 紧急线程（优先级 4 < 阈值 6）：即使工作线程提高抢占阈值至 6，本线程仍可立即抢占。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void urgent_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_urgent_sem, TX_WAIT_FOREVER));
        if (g_in_critical != 0u)
        {
            g_urgent_hit_in_crit = 1u;
        }
    }
}

/** @brief 中等优先级线程（优先级 10 >= 阈值 6）：临界阶段被阈值挡住，恢复阈值后立刻抢占运行。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void medium_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_medium_sem, TX_WAIT_FOREVER));
        if (g_in_critical != 0u)
        {
            g_medium_hit_in_crit = 1u;
        }
        else
        {
            g_medium_after_restore++;
        }
    }
}

/** @brief 低优先级工作线程（优先级 14）：临时将抢占阈值提高至 6 保护临界阶段，结束后恢复至 14。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    const ULONG crit_ticks = example_ms_to_ticks(50u);
    ULONG round = 0u;

    /* 等待紧急线程与中等优先级线程均已阻塞在各自信号量上。 */
    EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(40u)));
    EXAMPLE_LOG_INFO(TAG, "preemption-threshold demo started (worker=14 th=6 med=10 urg=4)");

    for (;;)
    {
        ++round;
        UINT old_thresh = 0u;
        UINT restored_from = 0u;

        /* 将抢占阈值从 14 提高到 6（TX_EX_PRIO_HIGH）：仅优先级 0~5 可抢占，6~13 将被推迟。 */
        EXAMPLE_CHECK(tx_thread_preemption_change(&g_worker_thread, TX_EX_PRIO_HIGH, &old_thresh));
        EXAMPLE_ASSERT(old_thresh == TX_EX_PRIO_LOW);

        g_in_critical = 1u;
        g_urgent_hit_in_crit = 0u;
        g_medium_hit_in_crit = 0u;

        /* 1. 唤醒中等优先级线程（优先级 10 >= 阈值 6）：它进入就绪态，但不能抢占当前临界段。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_medium_sem));

        /* 2. 唤醒紧急线程（优先级 4 < 阈值 6）：高于阈值，立即穿透抢占并置位 g_urgent_hit_in_crit。
         */
        EXAMPLE_CHECK(tx_semaphore_put(&g_urgent_sem));

        /* 3. 在受保护临界阶段持续 50 ms 运算，核实中等优先级线程全程未能抢占。 */
        ULONG start = tx_time_get();
        volatile ULONG spin_acc = 0u;
        while (example_ticks_elapsed(start, tx_time_get()) < crit_ticks)
        {
            spin_acc++;
        }
        EXAMPLE_UNUSED(spin_acc);

        EXAMPLE_ASSERT(g_urgent_hit_in_crit == 1u);
        EXAMPLE_ASSERT(g_medium_hit_in_crit == 0u);

        /* 4. 退出临界阶段并恢复抢占阈值到 14：就绪队列中等待的 medium_thread 立即获得抢占！ */
        g_in_critical = 0u;
        EXAMPLE_CHECK(tx_thread_preemption_change(&g_worker_thread, old_thresh, &restored_from));
        EXAMPLE_ASSERT(restored_from == TX_EX_PRIO_HIGH);

        /* 控制权返回此处时，medium_thread 必然已经抢占执行完毕并重新阻塞。 */
        EXAMPLE_ASSERT(g_medium_after_restore == round);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu urgent_pierced=%u med_blocked=%u med_after=%lu", round,
                         g_urgent_hit_in_crit, (UINT)(g_medium_hit_in_crit == 0u),
                         g_medium_after_restore);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(400u)));
    }
}

/** @brief 创建紧急（4）、中等（10）、低优先级工作（14）三个线程及触发信号量。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    UINT status = tx_semaphore_create(&g_urgent_sem, "urgent_sem", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_medium_sem, "medium_sem", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_urgent_thread, "urgent", urgent_thread_entry, 0u, g_urgent_stack,
                              sizeof(g_urgent_stack), TX_EX_PRIO_HIGHEST, TX_EX_PRIO_HIGHEST,
                              TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_medium_thread, "medium", medium_thread_entry, 0u, g_medium_stack,
                              sizeof(g_medium_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                              TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_worker_thread, "worker", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), TX_EX_PRIO_LOW, TX_EX_PRIO_LOW,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
