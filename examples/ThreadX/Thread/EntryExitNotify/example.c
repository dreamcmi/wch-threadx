/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 线程进入与退出通知示例：演示 tx_thread_entry_exit_notify 在线程首次进入、
 *        自然返回完成与外部强制终止时触发 TX_THREAD_ENTRY / TX_THREAD_EXIT 回调。
 */
#include "tx_example_common.h"

#define TAG "TX_ENTRY_EXIT"

static TX_THREAD g_mgr_thread;
static TX_THREAD g_task_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_mgr_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_task_stack[TX_EX_STACK_SMALL];

static TX_SEMAPHORE g_task_done_sem;

static volatile UINT g_task_mode = 0u; /* 0: 自然返回完成；1: 循环运行待外部终止 */
static volatile ULONG g_entry_events = 0u;
static volatile ULONG g_exit_events = 0u;
static volatile ULONG g_last_entry_tick = 0u;
static volatile ULONG g_last_exit_tick = 0u;

/** @brief 线程进入/退出通知回调：由 ThreadX 内核在入口前与退出/终止时自动调用。
 *  @param thread_ptr 触发通知的目标线程控制块。
 *  @param type TX_THREAD_ENTRY（进入）或 TX_THREAD_EXIT（退出/终止）。
 *  @details 在 TX_THREAD_EXIT 回调执行期间，目标线程尚未完全脱离调度链表（tx_thread_suspending
 *           仍为真），因此不可在回调内调用 tx_thread_reset()、tx_thread_delete() 或阻塞 API。
 */
static void task_entry_exit_notify(TX_THREAD *thread_ptr, UINT type)
{
    EXAMPLE_ASSERT(thread_ptr == &g_task_thread);

    if (type == TX_THREAD_ENTRY)
    {
        g_entry_events++;
        g_last_entry_tick = tx_time_get();
    }
    else if (type == TX_THREAD_EXIT)
    {
        g_exit_events++;
        g_last_exit_tick = tx_time_get();
    }
}

/** @brief 受观察工作线程：按 g_task_mode 分别演示自然返回（TX_COMPLETED）与等待终止。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void task_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    if (g_task_mode == 0u)
    {
        /* 模式 0：短暂运行后自然返回，内核外壳随后切入 TX_COMPLETED 并触发 TX_THREAD_EXIT。 */
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(80u)));
        EXAMPLE_CHECK(tx_semaphore_put(&g_task_done_sem));
        return;
    }

    /* 模式 1：保持循环运行，直至管理线程调用 tx_thread_terminate() 触发 TX_THREAD_EXIT。 */
    for (;;)
    {
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(40u)));
    }
}

/** @brief 管理线程：每轮依次演示“自然返回退出”和“强制终止退出”两种通知路径。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void mgr_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;
    UINT state = TX_READY;

    EXAMPLE_LOG_INFO(TAG, "entry/exit notify demo started");
    for (;;)
    {
        ++round;

        /* 场景 A：自然返回完成 -> 触发 TX_THREAD_ENTRY 与 TX_THREAD_EXIT（TX_COMPLETED）。 */
        ULONG e0 = g_entry_events;
        ULONG x0 = g_exit_events;
        g_task_mode = 0u;
        EXAMPLE_CHECK(tx_thread_resume(&g_task_thread));
        EXAMPLE_CHECK(tx_semaphore_get(&g_task_done_sem, TX_WAIT_FOREVER));
        /* 给内核线程外壳留出短暂时间完成退场清理与 TX_THREAD_EXIT 回调。 */
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(20u)));

        EXAMPLE_CHECK(tx_thread_info_get(&g_task_thread, TX_NULL, &state, TX_NULL, TX_NULL, TX_NULL,
                                         TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(state == TX_COMPLETED);
        EXAMPLE_ASSERT(g_entry_events == e0 + 1u);
        EXAMPLE_ASSERT(g_exit_events == x0 + 1u);

        /* tx_thread_reset() 保留已注册的 entry/exit 通知回调，无需重复注册。 */
        EXAMPLE_CHECK(tx_thread_reset(&g_task_thread));

        /* 场景 B：外部强制终止 -> 触发 TX_THREAD_ENTRY 与 TX_THREAD_EXIT（TX_TERMINATED）。 */
        g_task_mode = 1u;
        EXAMPLE_CHECK(tx_thread_resume(&g_task_thread));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(80u)));
        EXAMPLE_CHECK(tx_thread_terminate(&g_task_thread));

        EXAMPLE_CHECK(tx_thread_info_get(&g_task_thread, TX_NULL, &state, TX_NULL, TX_NULL, TX_NULL,
                                         TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(state == TX_TERMINATED);
        EXAMPLE_ASSERT(g_entry_events == e0 + 2u);
        EXAMPLE_ASSERT(g_exit_events == x0 + 2u);

        EXAMPLE_CHECK(tx_thread_reset(&g_task_thread));

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu entries=%lu exits=%lu last_in=%lu last_out=%lu", round,
                         g_entry_events, g_exit_events, g_last_entry_tick, g_last_exit_tick);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(300u)));
    }
}

/** @brief 创建线程并在受观察线程启动前注册进入/退出通知回调。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_semaphore_create(&g_task_done_sem, "task_done", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    /* 先以 TX_DONT_START 创建，确保回调在首次进入前完成注册，避免丢失首次 TX_THREAD_ENTRY。 */
    status = tx_thread_create(&g_task_thread, "task", task_thread_entry, 0u, g_task_stack,
                              sizeof(g_task_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                              TX_NO_TIME_SLICE, TX_DONT_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_entry_exit_notify(&g_task_thread, task_entry_exit_notify);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_mgr_thread, "mgr", mgr_thread_entry, 0u, g_mgr_stack,
                            sizeof(g_mgr_stack), TX_EX_PRIO_HIGH, TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
