/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 运行期动态优先级调整示例：演示 tx_thread_priority_change 在运行期提升和恢复
 *        线程优先级，并实时验证就绪线程的执行顺序反转。
 */
#include "tx_example_common.h"

#define TAG "TX_DYN_PRIO"

static TX_THREAD g_ctrl_thread;
static TX_THREAD g_worker_a_thread;
static TX_THREAD g_worker_b_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_ctrl_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_worker_a_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_worker_b_stack[TX_EX_STACK_SMALL];

static TX_SEMAPHORE g_go_a_sem;
static TX_SEMAPHORE g_go_b_sem;
static TX_SEMAPHORE g_done_sem;

static volatile char g_first_runner = '\0';

/** @brief 通用竞跑工作线程：被同时唤醒时抢先在 g_first_runner 留下自身标记。
 *  @param thread_input 线程标记字符（'A' 或 'B'）。
 */
static void racer_thread_entry(ULONG thread_input)
{
    char mark = (char)thread_input;
    TX_SEMAPHORE *go_sem = (mark == 'A') ? &g_go_a_sem : &g_go_b_sem;

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(go_sem, TX_WAIT_FOREVER));
        if (g_first_runner == '\0')
        {
            g_first_runner = mark;
        }
        EXAMPLE_CHECK(tx_semaphore_put(&g_done_sem));
    }
}

/** @brief 同时释放 A/B 两个线程，返回率先得到调度的线程标记。
 *  @return 'A' 或 'B'。
 */
static char run_race_once(void)
{
    g_first_runner = '\0';
    /* 控制线程处于 TX_EX_PRIO_HIGHEST，连续释放 A/B 期间不会被抢占。 */
    EXAMPLE_CHECK(tx_semaphore_put(&g_go_a_sem));
    EXAMPLE_CHECK(tx_semaphore_put(&g_go_b_sem));

    EXAMPLE_CHECK(tx_semaphore_get(&g_done_sem, TX_WAIT_FOREVER));
    EXAMPLE_CHECK(tx_semaphore_get(&g_done_sem, TX_WAIT_FOREVER));
    /* 给稍晚结束的线程留出回到信号量等待的时间。 */
    EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(10u)));
    return g_first_runner;
}

/** @brief 控制线程：周期对比 A 原始低优先级与动态提权至高优先级后的调度赢家变化。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void ctrl_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(40u)));
    EXAMPLE_LOG_INFO(TAG, "dynamic priority demo started (A init=14, B fixed=10)");

    for (;;)
    {
        ++round;
        UINT old_prio = 0u;
        UINT cur_prio = 0u;
        UINT info_prio = 0u;

        /* 阶段 1：默认优先级 A(14) 低于 B(10)，因此 B 必然率先运行。 */
        char win_before = run_race_once();
        EXAMPLE_ASSERT(win_before == 'B');

        /* 阶段 2：将 A 的优先级动态提升至 6（TX_EX_PRIO_HIGH），高于 B(10)。
           注意：tx_thread_priority_change() 会同时把抢占阈值重置为新优先级。 */
        EXAMPLE_CHECK(tx_thread_priority_change(&g_worker_a_thread, TX_EX_PRIO_HIGH, &old_prio));
        EXAMPLE_ASSERT(old_prio == TX_EX_PRIO_LOW);

        EXAMPLE_CHECK(tx_thread_info_get(&g_worker_a_thread, TX_NULL, TX_NULL, TX_NULL, &info_prio,
                                         TX_NULL, TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(info_prio == TX_EX_PRIO_HIGH);

        char win_boosted = run_race_once();
        EXAMPLE_ASSERT(win_boosted == 'A');

        /* 阶段 3：将 A 的优先级恢复为原来的 14，验证可平滑降权回默认态。 */
        EXAMPLE_CHECK(tx_thread_priority_change(&g_worker_a_thread, old_prio, &cur_prio));
        EXAMPLE_ASSERT(cur_prio == TX_EX_PRIO_HIGH);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu A(14) vs B(10)->%c | A(6) vs B(10)->%c | restored=%u",
                         round, win_before, win_boosted, old_prio);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(400u)));
    }
}

/** @brief 创建控制线程与 A（初始 14）、B（固定 10）两个竞跑线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    UINT status = tx_semaphore_create(&g_go_a_sem, "go_a", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_go_b_sem, "go_b", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_done_sem, "done_sem", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_worker_a_thread, "worker_a", racer_thread_entry, (ULONG)'A',
                              g_worker_a_stack, sizeof(g_worker_a_stack), TX_EX_PRIO_LOW,
                              TX_EX_PRIO_LOW, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_worker_b_thread, "worker_b", racer_thread_entry, (ULONG)'B',
                              g_worker_b_stack, sizeof(g_worker_b_stack), TX_EX_PRIO_MEDIUM,
                              TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_ctrl_thread, "ctrl", ctrl_thread_entry, 0u, g_ctrl_stack,
                            sizeof(g_ctrl_stack), TX_EX_PRIO_HIGHEST, TX_EX_PRIO_HIGHEST,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
