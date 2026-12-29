/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 运行期修改定时器周期示例：必须先 deactivate，再 change，最后 activate。
 */
#include "tx_example_common.h"

#define TAG "TX_TMR_CHG"

static TX_THREAD g_ctrl_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_ctrl_stack[TX_EX_STACK_SMALL];
static TX_TIMER g_var_timer;
static TX_SEMAPHORE g_fire_sem;

static volatile ULONG g_prev_tick = 0u;
static volatile ULONG g_interval_ticks = 0u;
static volatile ULONG g_fire_count = 0u;

/** @brief 可变周期定时器回调：计算本次与上次触发的节拍差，通知控制线程采样。
 *  @param input 定时器用户参数（未使用）。
 */
static void var_timer_callback(ULONG input)
{
    EXAMPLE_UNUSED(input);
    ULONG now = tx_time_get();
    /* 激活前已记录起点，启动或回绕时的 0 也是有效节拍。 */
    g_interval_ticks = example_ticks_elapsed(g_prev_tick, now);
    g_prev_tick = now;
    ++g_fire_count;
    (void)tx_semaphore_put(&g_fire_sem);
}

/** @brief 轮流将周期切换为 100 ms、250 ms 与 500 ms，实测每次切换后的真实间隔。
 *  @param thread_input 线程参数（未使用）。
 */
static void ctrl_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    static const ULONG k_periods_ms[] = {100u, 250u, 500u};
    ULONG idx = 0u;
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "dynamic timer period change demo started");
    for (;;)
    {
        ULONG target_ms = k_periods_ms[idx];
        ULONG target_ticks = example_ms_to_ticks(target_ms);

        /* ThreadX 规则：tx_timer_change() 仅在定时器处于停用态时生效；
           若未先 deactivate，tx_timer_change() 虽返回 TX_SUCCESS 但不会修改内部节拍。 */
        EXAMPLE_CHECK(tx_timer_deactivate(&g_var_timer));
        EXAMPLE_CHECK(tx_timer_change(&g_var_timer, target_ticks, target_ticks));

        /* 清空残留信号量与上一周期时间戳，确保测量反映新周期。 */
        while (tx_semaphore_get(&g_fire_sem, TX_NO_WAIT) == TX_SUCCESS)
        {
        }
        g_prev_tick = tx_time_get();
        g_interval_ticks = 0u;

        EXAMPLE_CHECK(tx_timer_activate(&g_var_timer));

        /* 核对内部 reschedule_ticks 已更新为目标周期。 */
        ULONG reschedule = 0u;
        UINT active = TX_FALSE;
        EXAMPLE_CHECK(
            tx_timer_info_get(&g_var_timer, TX_NULL, &active, TX_NULL, &reschedule, TX_NULL));
        EXAMPLE_ASSERT(active == TX_TRUE);
        EXAMPLE_ASSERT(reschedule == target_ticks);

        /* 连续观察两次到期，验证首拍与重装拍均按新周期执行。 */
        for (UINT sample = 1u; sample <= 2u; ++sample)
        {
            EXAMPLE_CHECK(tx_semaphore_get(&g_fire_sem, example_ms_to_ticks(target_ms * 3u)));
            ULONG measured = g_interval_ticks;
            EXAMPLE_ASSERT(measured >= target_ticks && measured <= target_ticks + (sample == 1u));
            ULONG measured_ms = example_ticks_to_ms(measured);
            ++round;
            example_platform_heartbeat(round);
            EXAMPLE_LOG_INFO(TAG, "target=%lu ms sample=%u measured=%lu ms fires=%lu", target_ms,
                             sample, measured_ms, g_fire_count);
        }

        idx = (idx + 1u) % EXAMPLE_ARRAY_SIZE(k_periods_ms);
    }
}

/** @brief 创建信号量、初始停用的定时器与周期切换线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    const ULONG init_ticks = example_ms_to_ticks(100u);

    EXAMPLE_CHECK(tx_semaphore_create(&g_fire_sem, "chg_sem", 0u));
    EXAMPLE_CHECK(tx_timer_create(&g_var_timer, "var_tmr", var_timer_callback, 0u, init_ticks,
                                  init_ticks, TX_NO_ACTIVATE));
    return tx_thread_create(&g_ctrl_thread, "ctrl", ctrl_thread_entry, 0u, g_ctrl_stack,
                            sizeof(g_ctrl_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
