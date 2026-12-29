/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 线程终止、重置与安全删除示例：完整演示线程创建 -> 运行 -> 终止 -> 重置重启
 *        -> 再次终止 -> 删除与重建的生命周期闭环。
 */
#include "tx_example_common.h"

#define TAG "TX_TERM_RST"

static TX_THREAD g_mgr_thread;
static TX_THREAD g_ephemeral_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_mgr_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_ephemeral_stack[TX_EX_STACK_SMALL];

static volatile ULONG g_ephemeral_entries = 0u;
static volatile ULONG g_ephemeral_ticks = 0u;

/** @brief 短生命周期受管线程：每次从头启动时递增入口计数，并周期累加运行步数。
 *  @param thread_input 创建时传入的周期编号。
 */
static void ephemeral_thread_entry(ULONG thread_input)
{
    /* 局部变量在 tx_thread_reset() 后会随新栈帧重新初始化为 0。 */
    ULONG local_step = 0u;
    g_ephemeral_entries++;

    for (;;)
    {
        ++local_step;
        g_ephemeral_ticks = local_step + (thread_input * 1000u);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(40u)));
    }
}

/** @brief 生命周期管理线程：验证 terminate -> reset -> resume -> terminate -> delete。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void mgr_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG cycle = 0u;
    UINT state = TX_READY;

    EXAMPLE_LOG_INFO(TAG, "thread lifecycle manager started");
    for (;;)
    {
        ++cycle;

        /* 1. 创建新线程实例（复用同一静态控制块和栈空间，前提是上一轮已完成 delete）。 */
        EXAMPLE_CHECK(tx_thread_create(&g_ephemeral_thread, "ephemeral", ephemeral_thread_entry,
                                       cycle, g_ephemeral_stack, sizeof(g_ephemeral_stack),
                                       TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE,
                                       TX_AUTO_START));

        /* 允许线程运行若干步。 */
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(150u)));

        /* 2. 对运行中的线程直接删除会返回 TX_DELETE_ERROR，须先终止或等待其自然完成。 */
        EXAMPLE_CHECK_STATUS(tx_thread_delete(&g_ephemeral_thread), TX_DELETE_ERROR);

        /* 3. 终止线程并确认进入 TX_TERMINATED 状态。 */
        EXAMPLE_CHECK(tx_thread_terminate(&g_ephemeral_thread));
        EXAMPLE_CHECK(tx_thread_info_get(&g_ephemeral_thread, TX_NULL, &state, TX_NULL, TX_NULL,
                                         TX_NULL, TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(state == TX_TERMINATED);

        ULONG entries_before_reset = g_ephemeral_entries;

        /* 4. 调用 tx_thread_reset() 重建初始栈帧，线程进入 TX_SUSPENDED 等待再次 resume。 */
        EXAMPLE_CHECK(tx_thread_reset(&g_ephemeral_thread));
        EXAMPLE_CHECK(tx_thread_info_get(&g_ephemeral_thread, TX_NULL, &state, TX_NULL, TX_NULL,
                                         TX_NULL, TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(state == TX_SUSPENDED);

        /* 5. 恢复已重置的线程，确认它重新从入口函数开头启动。 */
        EXAMPLE_CHECK(tx_thread_resume(&g_ephemeral_thread));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(150u)));
        EXAMPLE_ASSERT(g_ephemeral_entries == entries_before_reset + 1u);

        /* 6. 再次终止后安全删除，释放控制块以便下一轮重新创建。 */
        EXAMPLE_CHECK(tx_thread_terminate(&g_ephemeral_thread));
        EXAMPLE_CHECK(tx_thread_delete(&g_ephemeral_thread));

        example_platform_heartbeat(cycle);
        EXAMPLE_LOG_INFO(TAG, "cycle=%lu entries=%lu last_val=%lu deleted=OK", cycle,
                         g_ephemeral_entries, g_ephemeral_ticks);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(300u)));
    }
}

/** @brief 创建高优先级生命周期管理线程。
 *  @return TX_SUCCESS 表示创建成功。
 */
UINT example_init(void)
{
    return tx_thread_create(&g_mgr_thread, "mgr", mgr_thread_entry, 0u, g_mgr_stack,
                            sizeof(g_mgr_stack), TX_EX_PRIO_HIGH, TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
