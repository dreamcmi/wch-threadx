/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 系统 Tick 获取与时间基准换算示例：展示 tx_time_get() 与硬件高精度计数配合。
 */
#include "tx_example_common.h"

#define TAG "TX_SYSTICK"

static TX_THREAD g_clock_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_clock_stack[TX_EX_STACK_SMALL];

/** @brief 周期读取系统 Tick、换算运行时间并与高精度硬件计数器交叉校验。
 *  @param thread_input 线程参数（未使用）。
 */
static void clock_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    const ULONG sample_ms = 500u;
    const ULONG sample_ticks = example_ms_to_ticks(sample_ms);
    const ULONG cycle_hz = example_platform_cycle_freq_hz();
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "tick_hz=%lu cycle_hz=%lu sample=%lu ms (%lu ticks)",
                     (ULONG)TX_TIMER_TICKS_PER_SECOND, cycle_hz, sample_ms, sample_ticks);

    ULONG prev_tick = tx_time_get();
    ULONG prev_cycle = example_platform_cycle_get();

    for (;;)
    {
        EXAMPLE_CHECK(tx_thread_sleep(sample_ticks));

        ULONG now_tick = tx_time_get();
        ULONG now_cycle = example_platform_cycle_get();
        ULONG delta_ticks = example_ticks_elapsed(prev_tick, now_tick);
        ULONG delta_us = example_cycles_to_us(prev_cycle, now_cycle);
        ULONG uptime_ms = example_ticks_to_ms(now_tick);

        prev_tick = now_tick;
        prev_cycle = now_cycle;

        ++round;
        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu tick=%lu uptime=%lu.%03lu s delta=%lu ticks (%lu us)",
                         round, now_tick, uptime_ms / 1000u, uptime_ms % 1000u, delta_ticks,
                         delta_us);
    }
}

/** @brief 创建系统时间基准观察线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    return tx_thread_create(&g_clock_thread, "sys_clock", clock_thread_entry, 0u, g_clock_stack,
                            sizeof(g_clock_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
