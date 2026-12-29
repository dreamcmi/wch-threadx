/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 时间片轮转调度示例：两个同优先级线程配置非零 time_slice，在不主动让出 CPU
 *        的情况下由系统节拍自动按时间片公平交替执行。
 */
#include "tx_example_common.h"

#define TAG "TX_TIMESLICE"
#define SLICE_MS 20u
#define WINDOW_MS 140u

static TX_THREAD g_observer_thread;
static TX_THREAD g_slice_a_thread;
static TX_THREAD g_slice_b_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_observer_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_slice_a_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_slice_b_stack[TX_EX_STACK_SMALL];

static TX_SEMAPHORE g_go_a_sem;
static TX_SEMAPHORE g_go_b_sem;

static volatile UINT g_window_open = 0u;
static volatile ULONG g_work_a = 0u;
static volatile ULONG g_work_b = 0u;

/** @brief 时间片工作线程公共入口：在观测窗口内持续做 CPU 运算，不主动休眠或 relinquish。
 *  @param thread_input 线程编号（0 表示 A，1 表示 B）。
 */
static void slice_worker_entry(ULONG thread_input)
{
    UINT id = (UINT)thread_input;
    TX_SEMAPHORE *go_sem = (id == 0u) ? &g_go_a_sem : &g_go_b_sem;
    volatile ULONG *work_counter = (id == 0u) ? &g_work_a : &g_work_b;

    for (;;)
    {
        /* 观测窗口外阻塞在信号量上，不浪费 CPU。 */
        EXAMPLE_CHECK(tx_semaphore_get(go_sem, TX_WAIT_FOREVER));

        /* 观测窗口内模拟纯 CPU 计算任务，仅依赖内核 20 ms 时间片耗尽触发同优先级轮转。 */
        while (g_window_open != 0u)
        {
            (*work_counter)++;
        }
    }
}

/** @brief 高优先级观测线程：打开 140 ms 并发窗口后，检查两个同优先级线程的轮转调度次数。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void observer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    /* 等待 A/B 完成初始化并挂起在启动信号量上。 */
    EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(40u)));
    EXAMPLE_LOG_INFO(TAG, "time-slicing demo started (slice=%ums window=%ums)", (unsigned)SLICE_MS,
                     (unsigned)WINDOW_MS);

    for (;;)
    {
        ++round;
        ULONG runs_a0 = 0u;
        ULONG runs_b0 = 0u;
        ULONG runs_a1 = 0u;
        ULONG runs_b1 = 0u;

        EXAMPLE_CHECK(tx_thread_info_get(&g_slice_a_thread, TX_NULL, TX_NULL, &runs_a0, TX_NULL,
                                         TX_NULL, TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_CHECK(tx_thread_info_get(&g_slice_b_thread, TX_NULL, TX_NULL, &runs_b0, TX_NULL,
                                         TX_NULL, TX_NULL, TX_NULL, TX_NULL));

        g_work_a = 0u;
        g_work_b = 0u;
        g_window_open = 1u;
        EXAMPLE_CHECK(tx_semaphore_put(&g_go_a_sem));
        EXAMPLE_CHECK(tx_semaphore_put(&g_go_b_sem));

        /* 观测线程休眠 140 ms，期间 A 和 B 按 20 ms 时间片交替运行约 7 次。 */
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(WINDOW_MS)));

        /* 高优先级观测线程抢占并关闭窗口，再短暂休眠让 A/B 各自退出循环回到信号量等待。 */
        g_window_open = 0u;
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(20u)));

        EXAMPLE_CHECK(tx_thread_info_get(&g_slice_a_thread, TX_NULL, TX_NULL, &runs_a1, TX_NULL,
                                         TX_NULL, TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_CHECK(tx_thread_info_get(&g_slice_b_thread, TX_NULL, TX_NULL, &runs_b1, TX_NULL,
                                         TX_NULL, TX_NULL, TX_NULL, TX_NULL));

        ULONG delta_a = runs_a1 - runs_a0;
        ULONG delta_b = runs_b1 - runs_b0;
        EXAMPLE_ASSERT(g_work_a > 0u && g_work_b > 0u);
        EXAMPLE_ASSERT(delta_a >= 2u && delta_b >= 2u);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu A(runs=+%lu work=%lu) B(runs=+%lu work=%lu)", round,
                         delta_a, g_work_a, delta_b, g_work_b);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(400u)));
    }
}

/** @brief 创建两个带 20 ms 时间片的同优先级线程与一个高优先级观测线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    const ULONG slice_ticks = example_ms_to_ticks(SLICE_MS);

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

    /* 两个工作线程使用相同优先级 TX_EX_PRIO_MEDIUM 与相同的非零时间片 slice_ticks。 */
    status = tx_thread_create(&g_slice_a_thread, "slice_a", slice_worker_entry, 0u, g_slice_a_stack,
                              sizeof(g_slice_a_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                              slice_ticks, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_slice_b_thread, "slice_b", slice_worker_entry, 1u, g_slice_b_stack,
                              sizeof(g_slice_b_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                              slice_ticks, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_observer_thread, "observer", observer_thread_entry, 0u,
                            g_observer_stack, sizeof(g_observer_stack), TX_EX_PRIO_HIGH,
                            TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
}
