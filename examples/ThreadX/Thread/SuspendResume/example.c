/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 线程延迟启动、挂起与恢复示例：演示 TX_DONT_START、tx_thread_suspend 与
 *        tx_thread_resume。
 */
#include "tx_example_common.h"

#define TAG "TX_SUSP_RES"

static TX_THREAD g_ctrl_thread;
static TX_THREAD g_worker_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_ctrl_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[TX_EX_STACK_SMALL];

static volatile ULONG g_worker_beats = 0u;
static volatile UINT g_self_suspend_req = 0u;

/** @brief 受控工作线程：每 80 ms 递增计数，收到请求时演示主动自挂起。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        g_worker_beats++;
        if (g_self_suspend_req != 0u)
        {
            g_self_suspend_req = 0u;
            /* 线程可以显式挂起自身，直到其他线程调用 tx_thread_resume() 才恢复执行。 */
            EXAMPLE_CHECK(tx_thread_suspend(tx_thread_identify()));
            continue;
        }
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(80u)));
    }
}

/** @brief 控制线程：先验证 TX_DONT_START 初始挂起态，再循环演示外部挂起、自挂起与恢复。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void ctrl_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;
    UINT state = TX_READY;

    /* 以 TX_DONT_START 创建的线程初始处于 TX_SUSPENDED，尚未执行过任何指令。 */
    EXAMPLE_CHECK(tx_thread_info_get(&g_worker_thread, TX_NULL, &state, TX_NULL, TX_NULL, TX_NULL,
                                     TX_NULL, TX_NULL, TX_NULL));
    EXAMPLE_ASSERT(state == TX_SUSPENDED);
    EXAMPLE_ASSERT(g_worker_beats == 0u);
    EXAMPLE_LOG_INFO(TAG, "worker initial state=%s beats=%lu (TX_DONT_START)",
                     tx_example_thread_state_str(state), g_worker_beats);

    for (;;)
    {
        ++round;

        /* 阶段 1：恢复工作线程，让其自由运行 260 ms。 */
        EXAMPLE_CHECK(tx_thread_resume(&g_worker_thread));
        ULONG before_run = g_worker_beats;
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(260u)));
        ULONG after_run = g_worker_beats;
        EXAMPLE_ASSERT(after_run > before_run);

        /* 阶段 2：由控制线程外部挂起工作线程，确认其在 200 ms 内计数完全静止。 */
        EXAMPLE_CHECK(tx_thread_suspend(&g_worker_thread));
        ULONG frozen = g_worker_beats;
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(200u)));
        EXAMPLE_ASSERT(g_worker_beats == frozen);

        /* 阶段 3：恢复工作线程并触发一次主动自挂起，随后核对状态变为 TX_SUSPENDED。 */
        g_self_suspend_req = 1u;
        EXAMPLE_CHECK(tx_thread_resume(&g_worker_thread));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(120u)));
        EXAMPLE_CHECK(tx_thread_info_get(&g_worker_thread, TX_NULL, &state, TX_NULL, TX_NULL,
                                         TX_NULL, TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(state == TX_SUSPENDED);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu run_delta=%lu frozen=%lu self_susp=%s", round,
                         after_run - before_run, frozen, tx_example_thread_state_str(state));

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(200u)));
    }
}

/** @brief 创建自动启动的控制线程与延迟启动（TX_DONT_START）的工作线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    /* 工作线程采用 TX_DONT_START，内核启动后保持挂起，直至控制线程显式 resume。 */
    UINT status = tx_thread_create(&g_worker_thread, "worker", worker_thread_entry, 0u,
                                   g_worker_stack, sizeof(g_worker_stack), TX_EX_PRIO_MEDIUM,
                                   TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_DONT_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_ctrl_thread, "ctrl", ctrl_thread_entry, 0u, g_ctrl_stack,
                            sizeof(g_ctrl_stack), TX_EX_PRIO_HIGH, TX_EX_PRIO_HIGH,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
