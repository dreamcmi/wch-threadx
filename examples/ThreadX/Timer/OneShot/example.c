/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 单次软件定时器示例：reschedule_ticks=0 时仅到期一次，再次触发需重设时长。
 */
#include "tx_example_common.h"

#define TAG "TX_TMR_ONE"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[TX_EX_STACK_SMALL];
static TX_TIMER g_oneshot_timer;
static TX_SEMAPHORE g_fire_sem;

static volatile ULONG g_fire_count = 0u;
static volatile ULONG g_fire_tick = 0u;
static ULONG g_first_arm_tick;

/** @brief 单次定时器到期回调。
 *  @param input 创建定时器时传入的参数。
 *  @details 小容量 WCH 芯片可能开启 TX_TIMER_PROCESS_IN_ISR，回调不得阻塞或调用重型日志。
 */
static void oneshot_callback(ULONG input)
{
    EXAMPLE_UNUSED(input);
    g_fire_tick = tx_time_get();
    ++g_fire_count;
    (void)tx_semaphore_put(&g_fire_sem);
}

/** @brief 演示单次定时器到期、状态校验与重新装填。
 *  @param thread_input 线程参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    const ULONG delay_ticks = example_ms_to_ticks(300u);
    ULONG round = 0u;
    ULONG arm_tick = g_first_arm_tick;

    EXAMPLE_LOG_INFO(TAG, "one-shot timer demo started (delay=%lu ms)", 300UL);
    for (;;)
    {
        /* 等待回调释放信号量，预留充足超时以防异常卡死。 */
        EXAMPLE_CHECK(tx_semaphore_get(&g_fire_sem, example_ms_to_ticks(1000u)));

        TX_NAME_CONST CHAR *name = TX_NULL;
        UINT active = TX_TRUE;
        ULONG remaining = 0u;
        ULONG reschedule = 0u;
        EXAMPLE_CHECK(
            tx_timer_info_get(&g_oneshot_timer, &name, &active, &remaining, &reschedule, TX_NULL));

        /* 确认单次定时器到期后自动停用且重装周期为 0。 */
        EXAMPLE_ASSERT(active == TX_FALSE);
        EXAMPLE_ASSERT(remaining == 0u);
        EXAMPLE_ASSERT(reschedule == 0u);

        ++round;
        ULONG elapsed = example_ticks_elapsed(arm_tick, g_fire_tick);
        EXAMPLE_ASSERT(elapsed >= delay_ticks && elapsed <= delay_ticks + 1u);
        ULONG elapsed_ms = example_ticks_to_ms(elapsed);
        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu timer=%s fires=%lu elapsed=%lu ms active=%u", round,
                         name ? name : "?", g_fire_count, elapsed_ms, active);

        /* 额外休眠观察，确认单次定时器不会自动再次触发。 */
        ULONG count_before = g_fire_count;
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(400u)));
        EXAMPLE_ASSERT(g_fire_count == count_before);

        /* 单次到期后先验证直接激活失败，再重装下一轮；不依赖轮次是否回绕。 */
        EXAMPLE_CHECK_STATUS(tx_timer_activate(&g_oneshot_timer), TX_ACTIVATE_ERROR);
        EXAMPLE_CHECK(tx_timer_change(&g_oneshot_timer, delay_ticks, 0u));
        arm_tick = tx_time_get();
        EXAMPLE_CHECK(tx_timer_activate(&g_oneshot_timer));
    }
}

/** @brief 创建信号量、单次软件定时器与监控线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    const ULONG delay_ticks = example_ms_to_ticks(300u);

    EXAMPLE_CHECK(tx_semaphore_create(&g_fire_sem, "oneshot_sem", 0u));
    /* reschedule_ticks 传 0 表示单次触发，TX_AUTO_ACTIVATE 使首轮启动后立即倒计时。 */
    g_first_arm_tick = tx_time_get();
    EXAMPLE_CHECK(tx_timer_create(&g_oneshot_timer, "oneshot_tmr", oneshot_callback, 1u,
                                  delay_ticks, 0u, TX_AUTO_ACTIVATE));
    return tx_thread_create(&g_worker_thread, "worker", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
