/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 定时器动态启动与停止示例：演示 TX_NO_ACTIVATE、tx_timer_activate 与
 * tx_timer_deactivate。
 */
#include "tx_example_common.h"

#define TAG "TX_TMR_CTL"

static TX_THREAD g_ctrl_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_ctrl_stack[TX_EX_STACK_SMALL];
static TX_TIMER g_ctrl_timer;

static volatile ULONG g_fire_count = 0u;

/** @brief 受控定时器回调：仅递增到期计数，避免在回调中阻塞。
 *  @param input 定时器用户参数（未使用）。
 */
static void controlled_callback(ULONG input)
{
    EXAMPLE_UNUSED(input);
    ++g_fire_count;
}

/** @brief 控制线程：周期性启用、验证重复激活错误、停用并验证静默期不再触发。
 *  @param thread_input 线程参数（未使用）。
 */
static void ctrl_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG cycle = 0u;

    /* 初始以 TX_NO_ACTIVATE 创建，此时定时器应处于未激活状态。 */
    UINT active = TX_TRUE;
    EXAMPLE_CHECK(tx_timer_info_get(&g_ctrl_timer, TX_NULL, &active, TX_NULL, TX_NULL, TX_NULL));
    EXAMPLE_ASSERT(active == TX_FALSE);
    EXAMPLE_LOG_INFO(TAG, "timer created inactive (TX_NO_ACTIVATE)");

    for (;;)
    {
        ++cycle;
        ULONG count_before = g_fire_count;

        /* 1. 动态激活定时器，允许以 100 ms 周期运行 350 ms（预期触发 3 次以上）。 */
        EXAMPLE_CHECK(tx_timer_activate(&g_ctrl_timer));
        /* 对已激活定时器再次调用 tx_timer_activate() 应返回 TX_ACTIVATE_ERROR。 */
        EXAMPLE_CHECK_STATUS(tx_timer_activate(&g_ctrl_timer), TX_ACTIVATE_ERROR);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(350u)));

        /* 2. 动态停用定时器，记录停用时剩余节拍与触发次数。 */
        EXAMPLE_CHECK(tx_timer_deactivate(&g_ctrl_timer));
        ULONG active_fires = g_fire_count - count_before;
        ULONG remaining_after_stop = 0u;
        EXAMPLE_CHECK(tx_timer_info_get(&g_ctrl_timer, TX_NULL, &active, &remaining_after_stop,
                                        TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(active == TX_FALSE);
        EXAMPLE_ASSERT(active_fires >= 3u);

        /* 3. 停用状态下等待 300 ms，确认回调不再执行。 */
        ULONG frozen_count = g_fire_count;
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(300u)));
        EXAMPLE_ASSERT(g_fire_count == frozen_count);

        example_platform_heartbeat(cycle);
        EXAMPLE_LOG_INFO(TAG, "cycle=%lu active_fires=%lu total=%lu stopped_rem=%lu ticks", cycle,
                         active_fires, g_fire_count, remaining_after_stop);
    }
}

/** @brief 创建默认未激活的周期定时器及控制线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    const ULONG period_ticks = example_ms_to_ticks(100u);

    EXAMPLE_CHECK(tx_timer_create(&g_ctrl_timer, "ctrl_tmr", controlled_callback, 0u, period_ticks,
                                  period_ticks, TX_NO_ACTIVATE));
    return tx_thread_create(&g_ctrl_thread, "ctrl", ctrl_thread_entry, 0u, g_ctrl_stack,
                            sizeof(g_ctrl_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
