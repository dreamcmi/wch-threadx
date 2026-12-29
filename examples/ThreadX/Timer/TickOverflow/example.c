/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 32 位 Tick 溢出回绕安全比较示例：结合 tx_time_set() 实测跨越 0xFFFFFFFF。
 */
#include "tx_example_common.h"

#define TAG "TX_WRAP"

static TX_THREAD g_wrap_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_wrap_stack[TX_EX_STACK_SMALL];

/** @brief 演示错误写法：直接比较 now >= start + timeout 在跨越 32 位上限时会失效。
 *  @param start 起始 Tick。
 *  @param now 当前 Tick。
 *  @param timeout 超时长度。
 *  @return 错误算法给出的过期判定结果（仅用于反例对照）。
 */
static UINT naive_deadline_expired(ULONG start, ULONG now, ULONG timeout)
{
    /* 反例：当 start=0xFFFFFF9C、timeout=200 时，deadline 回绕为 0x00000064；
       此时尚未到期的 now=0xFFFFFFC0 满足 now >= deadline，导致立即误判超时！ */
    ULONG deadline = start + timeout;
    return (now >= deadline) ? 1u : 0u;
}

/** @brief 静态向量自检：验证安全无符号差值算法在回绕前后均准确，并对比朴素算法缺陷。 */
static void verify_wrap_math_cases(void)
{
    const ULONG start = 0xFFFFFF9CUL;       /* 距 0xFFFFFFFF 还有 100 Tick */
    const ULONG timeout = 200u;             /* 目标到期点回绕至 0x00000064 */
    const ULONG before_wrap = 0xFFFFFFCEUL; /* 已过 50 Tick，尚未超时 */
    const ULONG at_zero = 0x00000000UL;     /* 已过 100 Tick，尚未超时 */
    const ULONG after_due = 0x00000064UL;   /* 已过 200 Tick，刚好到期 */

    /* 朴素加法比较在 before_wrap 处误判已超时，而无符号差值算法准确判定未超时。 */
    EXAMPLE_ASSERT(naive_deadline_expired(start, before_wrap, timeout) == 1u);
    EXAMPLE_ASSERT(example_timeout_expired(start, before_wrap, timeout) == 0u);
    EXAMPLE_ASSERT(example_ticks_elapsed(start, before_wrap) == 50u);
    EXAMPLE_ASSERT(example_timeout_remaining(start, before_wrap, timeout) == 150u);

    /* 刚跨越 0xFFFFFFFF -> 0x00000000 时，无符号减法依然连续。 */
    EXAMPLE_ASSERT(example_ticks_elapsed(start, at_zero) == 100u);
    EXAMPLE_ASSERT(example_timeout_expired(start, at_zero, timeout) == 0u);
    EXAMPLE_ASSERT(example_timeout_remaining(start, at_zero, timeout) == 100u);

    /* 达到 200 Tick 门限时准确触发超时。 */
    EXAMPLE_ASSERT(example_ticks_elapsed(start, after_due) == 200u);
    EXAMPLE_ASSERT(example_timeout_expired(start, after_due, timeout) == 1u);
    EXAMPLE_ASSERT(example_timeout_remaining(start, after_due, timeout) == 0u);
}

/** @brief 借助 tx_time_set() 构造真实 32 位回绕，实测无符号差值算法跨越 0xFFFFFFFF。
 *  @param thread_input 线程参数（未使用）。
 */
static void wrap_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    const ULONG pre_wrap_ticks = example_ms_to_ticks(120u);
    const ULONG timeout_ticks = example_ms_to_ticks(250u);
    const ULONG step_ticks = example_ms_to_ticks(50u);
    ULONG round = 0u;

    verify_wrap_math_cases();
    EXAMPLE_LOG_INFO(TAG, "static wrap math verified; starting live 0xFFFFFFFF wrap test");

    for (;;)
    {
        ++round;
        /* 将逻辑系统时间拨至距离 0xFFFFFFFF 仅 120 ms 处；
           tx_time_set() 仅改变 tx_time_get() 返回值，不影响内核内部定时器与睡眠调度。 */
        ULONG start_val = (ULONG)(0u - pre_wrap_ticks);
        tx_time_set(start_val);
        ULONG start_tick = tx_time_get();

        EXAMPLE_LOG_INFO(TAG, "round=%lu set start=0x%08lX (timeout=%lu ticks)", round, start_tick,
                         timeout_ticks);

        UINT wrapped_seen = 0u;
        while (!example_timeout_expired(start_tick, tx_time_get(), timeout_ticks))
        {
            ULONG now = tx_time_get();
            ULONG elapsed = example_ticks_elapsed(start_tick, now);
            ULONG rem = example_timeout_remaining(start_tick, now, timeout_ticks);
            if (now < start_tick)
            {
                wrapped_seen = 1u;
            }
            ULONG sleep_len = (rem < step_ticks) ? rem : step_ticks;
            if (sleep_len == 0u)
            {
                break;
            }
            EXAMPLE_LOG_INFO(TAG, "  now=0x%08lX elapsed=%lu rem=%lu wrapped=%u", now, elapsed, rem,
                             wrapped_seen);
            EXAMPLE_CHECK(tx_thread_sleep(sleep_len));
        }

        ULONG end_tick = tx_time_get();
        ULONG total_elapsed = example_ticks_elapsed(start_tick, end_tick);
        if (end_tick < start_tick)
        {
            wrapped_seen = 1u;
        }
        EXAMPLE_ASSERT(wrapped_seen == 1u);
        EXAMPLE_ASSERT(total_elapsed >= timeout_ticks);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu done end=0x%08lX total_elapsed=%lu ticks (wrap OK)", round,
                         end_tick, total_elapsed);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(500u)));
    }
}

/** @brief 创建 32 位 Tick 溢出回绕验证线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    return tx_thread_create(&g_wrap_thread, "tick_wrap", wrap_thread_entry, 0u, g_wrap_stack,
                            sizeof(g_wrap_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
