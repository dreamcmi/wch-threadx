/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 线程信息查询示例：演示 tx_thread_identify 与 tx_thread_info_get 遍历已创建线程
 *        链表并读取状态、运行次数、优先级、抢占阈值与时间片。
 */
#include "tx_example_common.h"

#define TAG "TX_INFO_GET"
#define MAX_INSPECT_THREADS 16u

static TX_THREAD g_inspector_thread;
static TX_THREAD g_sleeper_thread;
static TX_THREAD g_waiter_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_inspector_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_sleeper_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_waiter_stack[TX_EX_STACK_SMALL];

static TX_SEMAPHORE g_wake_sem;
static volatile ULONG g_waiter_wakes = 0u;

/** @brief 周期休眠线程：通常被观测为 TX_SLEEP 状态。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void sleeper_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(250u)));
    }
}

/** @brief 信号量等待线程：空闲时处于 TX_SEMAPHORE_SUSP 状态，收到通知后递增唤醒计数。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void waiter_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_wake_sem, TX_WAIT_FOREVER));
        g_waiter_wakes++;
    }
}

/** @brief 巡检线程：通过 tx_thread_identify 获取自身控制块，再沿 next_thread 遍历全部线程。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void inspector_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    /* tx_thread_identify() 返回当前正在运行的线程控制块指针（在 ISR 中返回被打断的线程）。 */
    TX_THREAD *self = tx_thread_identify();
    EXAMPLE_ASSERT(self == &g_inspector_thread);

    /* 等待其他线程完成首次挂起，确保观测到稳定的 SLEEP 与 SEMAPHORE_SUSP 状态。 */
    EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(50u)));

    for (;;)
    {
        ++round;
        TX_THREAD *cursor = self;
        UINT visited = 0u;

        EXAMPLE_LOG_INFO(TAG, "=== round=%lu thread snapshot ===", round);
        do
        {
            TX_NAME_CONST CHAR *name = TX_NULL;
            UINT state = 0u;
            ULONG run_count = 0u;
            UINT prio = 0u;
            UINT thresh = 0u;
            ULONG slice = 0u;
            TX_THREAD *next = TX_NULL;

            /* 不关心的输出参数可传 TX_NULL；这里查询全部核心属性及链表下一节点。 */
            EXAMPLE_CHECK(tx_thread_info_get(cursor, &name, &state, &run_count, &prio, &thresh,
                                             &slice, &next, TX_NULL));
            EXAMPLE_LOG_INFO(TAG, "  name=%s state=%s runs=%lu prio=%u th=%u slice=%lu",
                             name ? name : "(noname)", tx_example_thread_state_str(state),
                             run_count, prio, thresh, slice);
            cursor = next;
            ++visited;
        } while (cursor != TX_NULL && cursor != self && visited < MAX_INSPECT_THREADS);

        EXAMPLE_ASSERT(visited >= 3u);

        /* 唤醒 waiter 一次，使其 run_count 与唤醒计数在下一轮可见增长。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_wake_sem));
        example_platform_heartbeat(round);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(500u)));
    }
}

/** @brief 创建信号量与巡检、休眠、等待三个示例线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    UINT status = tx_semaphore_create(&g_wake_sem, "wake_sem", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_inspector_thread, "inspector", inspector_thread_entry, 0u,
                              g_inspector_stack, sizeof(g_inspector_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_sleeper_thread, "sleeper", sleeper_thread_entry, 0u,
                              g_sleeper_stack, sizeof(g_sleeper_stack), TX_EX_PRIO_MEDIUM,
                              TX_EX_PRIO_MEDIUM, example_ms_to_ticks(10u), TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_waiter_thread, "waiter", waiter_thread_entry, 0u, g_waiter_stack,
                            sizeof(g_waiter_stack), TX_EX_PRIO_LOW, TX_EX_PRIO_LOW,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
