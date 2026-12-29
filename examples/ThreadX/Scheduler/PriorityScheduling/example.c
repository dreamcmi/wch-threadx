/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 优先级调度示例：控制线程按“低 -> 中 -> 高”逆序释放 3 个工作线程，
 *        验证调度器严格按优先级高低以“高 -> 中 -> 低”顺序依次执行。
 */
#include "tx_example_common.h"

#define TAG "TX_PRIO_SCHED"

enum
{
    WORKER_HIGH = 0u,
    WORKER_MED = 1u,
    WORKER_LOW = 2u,
    WORKER_COUNT = 3u
};

static TX_THREAD g_ctrl_thread;
static TX_THREAD g_worker_threads[WORKER_COUNT];

static EXAMPLE_STACK_ALIGN UCHAR g_ctrl_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stacks[WORKER_COUNT][TX_EX_STACK_SMALL];

static TX_SEMAPHORE g_start_sem[WORKER_COUNT];
static TX_SEMAPHORE g_done_sem;

static volatile char g_order[WORKER_COUNT + 1u];
static volatile UINT g_order_idx = 0u;

/** @brief 通用工作线程入口：等待专属启动信号量，记录执行标记并通知控制线程。
 *  @param thread_input 工作线程索引（WORKER_HIGH / WORKER_MED / WORKER_LOW）。
 */
static void worker_entry(ULONG thread_input)
{
    static const char marks[WORKER_COUNT] = {'H', 'M', 'L'};
    UINT idx = (UINT)thread_input;
    EXAMPLE_ASSERT(idx < WORKER_COUNT);

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_start_sem[idx], TX_WAIT_FOREVER));

        UINT pos = g_order_idx;
        if (pos < WORKER_COUNT)
        {
            g_order[pos] = marks[idx];
            g_order_idx = pos + 1u;
        }
        EXAMPLE_CHECK(tx_semaphore_put(&g_done_sem));
    }
}

/** @brief 最高优先级控制线程：逆序唤醒 3 个工作线程，验证实际调度顺序恒为 "HML"。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void ctrl_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    /* 等待三个工作线程首次启动并挂起在各自的 g_start_sem 上。 */
    EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(40u)));
    EXAMPLE_LOG_INFO(TAG, "strict priority scheduling demo started");

    for (;;)
    {
        ++round;
        g_order_idx = 0u;
        g_order[0] = '\0';
        g_order[1] = '\0';
        g_order[2] = '\0';
        g_order[3] = '\0';

        /* 控制线程为 TX_EX_PRIO_HIGHEST，因此连续唤醒低/中/高三个线程期间不会被抢占，
           三个线程将同时进入就绪队列，随后由调度器严格按数值更小的优先级依次挑选。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_start_sem[WORKER_LOW]));
        EXAMPLE_CHECK(tx_semaphore_put(&g_start_sem[WORKER_MED]));
        EXAMPLE_CHECK(tx_semaphore_put(&g_start_sem[WORKER_HIGH]));

        /* 等待三个工作线程全部完成本轮记录。 */
        for (UINT i = 0u; i < WORKER_COUNT; ++i)
        {
            EXAMPLE_CHECK(tx_semaphore_get(&g_done_sem, TX_WAIT_FOREVER));
        }

        EXAMPLE_ASSERT(g_order_idx == WORKER_COUNT);
        EXAMPLE_ASSERT(g_order[0] == 'H' && g_order[1] == 'M' && g_order[2] == 'L');

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu release=L->M->H actual=%c%c%c", round, g_order[0],
                         g_order[1], g_order[2]);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(400u)));
    }
}

/** @brief 创建控制线程、三个不同优先级的工作线程与同步信号量。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    static CHAR *const worker_names[WORKER_COUNT] = {"prio_high", "prio_med", "prio_low"};
    static CHAR *const sem_names[WORKER_COUNT] = {"go_high", "go_med", "go_low"};
    static const UINT prios[WORKER_COUNT] = {TX_EX_PRIO_HIGH, TX_EX_PRIO_MEDIUM, TX_EX_PRIO_LOW};

    UINT status = tx_semaphore_create(&g_done_sem, "done_sem", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    for (UINT i = 0u; i < WORKER_COUNT; ++i)
    {
        status = tx_semaphore_create(&g_start_sem[i], sem_names[i], 0u);
        if (status != TX_SUCCESS)
        {
            return status;
        }
        status = tx_thread_create(&g_worker_threads[i], worker_names[i], worker_entry, (ULONG)i,
                                  g_worker_stacks[i], sizeof(g_worker_stacks[i]), prios[i],
                                  prios[i], TX_NO_TIME_SLICE, TX_AUTO_START);
        if (status != TX_SUCCESS)
        {
            return status;
        }
    }

    return tx_thread_create(&g_ctrl_thread, "ctrl", ctrl_thread_entry, 0u, g_ctrl_stack,
                            sizeof(g_ctrl_stack), TX_EX_PRIO_HIGHEST, TX_EX_PRIO_HIGHEST,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
