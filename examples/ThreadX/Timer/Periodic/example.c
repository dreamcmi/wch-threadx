/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 周期软件定时器示例：reschedule_ticks > 0 时按固定周期持续触发。
 */
#include "tx_example_common.h"

#define TAG "TX_TMR_PER"

static TX_THREAD g_monitor_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_monitor_stack[TX_EX_STACK_SMALL];
static TX_TIMER g_periodic_timer;
static TX_SEMAPHORE g_tick_sem;

static volatile ULONG g_fire_count = 0u;
static volatile ULONG g_last_tick = 0u;
static volatile ULONG g_last_delta_ticks = 0u;

/** @brief 周期定时器到期回调：记录触发次数与相邻触发间隔，并释放信号量唤醒监控线程。
 *  @param input 定时器用户参数，本例传入期望周期（毫秒）。
 */
static void periodic_callback(ULONG input)
{
    EXAMPLE_UNUSED(input);
    ULONG now = tx_time_get();
    if (g_fire_count > 0u)
    {
        g_last_delta_ticks = example_ticks_elapsed(g_last_tick, now);
    }
    g_last_tick = now;
    ++g_fire_count;
    (void)tx_semaphore_put(&g_tick_sem);
}

/** @brief 接收周期到期通知，核对实际周期与剩余节拍信息。
 *  @param thread_input 线程参数（未使用）。
 */
static void monitor_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    const ULONG period_ticks = example_ms_to_ticks(200u);

    EXAMPLE_LOG_INFO(TAG, "periodic timer started (period=%lu ticks / 200 ms)", period_ticks);
    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_tick_sem, example_ms_to_ticks(1000u)));

        ULONG count = g_fire_count;
        ULONG delta_ms = example_ticks_to_ms(g_last_delta_ticks);
        UINT active = TX_FALSE;
        ULONG remaining = 0u;
        ULONG reschedule = 0u;
        EXAMPLE_CHECK(tx_timer_info_get(&g_periodic_timer, TX_NULL, &active, &remaining,
                                        &reschedule, TX_NULL));

        EXAMPLE_ASSERT(active == TX_TRUE);
        EXAMPLE_ASSERT(reschedule == period_ticks);

        example_platform_heartbeat(count);
        EXAMPLE_LOG_INFO(TAG, "count=%lu delta=%lu ms remaining=%lu reschedule=%lu", count,
                         delta_ms, remaining, reschedule);
    }
}

/** @brief 创建信号量、200 ms 周期定时器及监控线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    const ULONG period_ticks = example_ms_to_ticks(200u);

    EXAMPLE_CHECK(tx_semaphore_create(&g_tick_sem, "periodic_sem", 0u));
    /* initial_ticks 与 reschedule_ticks 均为 200 ms，启用自动激活。 */
    EXAMPLE_CHECK(tx_timer_create(&g_periodic_timer, "periodic_tmr", periodic_callback, 200u,
                                  period_ticks, period_ticks, TX_AUTO_ACTIVATE));
    return tx_thread_create(&g_monitor_thread, "monitor", monitor_thread_entry, 0u, g_monitor_stack,
                            sizeof(g_monitor_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
