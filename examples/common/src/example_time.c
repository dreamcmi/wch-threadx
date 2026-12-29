/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example_time.c
 * @brief 毫秒与系统 Tick 转换及抗 32 位回绕的时间差/超时工具。
 */
#include "example_time.h"
#include "example_platform.h"

ULONG example_ms_to_ticks(ULONG ms)
{
    if (ms == 0u)
    {
        return 0u;
    }
    /* 使用 64 位运算防止 ms * TX_TIMER_TICKS_PER_SECOND 在大超时下发生 32 位乘法溢出。 */
    ULONG64 ticks = ((ULONG64)ms * (ULONG64)TX_TIMER_TICKS_PER_SECOND + 999ULL) / 1000ULL;
    if (ticks == 0ULL)
    {
        return 1u;
    }
    if (ticks > (ULONG64)TX_WAIT_FOREVER - 1ULL)
    {
        return TX_WAIT_FOREVER - 1u;
    }
    return (ULONG)ticks;
}

ULONG example_ticks_to_ms(ULONG ticks)
{
    ULONG64 ms = ((ULONG64)ticks * 1000ULL) / (ULONG64)TX_TIMER_TICKS_PER_SECOND;
    return (ULONG)ms;
}

ULONG example_ticks_elapsed(ULONG start_tick, ULONG now_tick)
{
    /* C 语言无符号整型减法按模 2^32 回绕，可正确处理 0xFFFFFFFF -> 0 的跨越。 */
    return (ULONG)(now_tick - start_tick);
}

UINT example_timeout_expired(ULONG start_tick, ULONG now_tick, ULONG timeout_ticks)
{
    return (example_ticks_elapsed(start_tick, now_tick) >= timeout_ticks) ? 1u : 0u;
}

ULONG example_timeout_remaining(ULONG start_tick, ULONG now_tick, ULONG timeout_ticks)
{
    ULONG elapsed = example_ticks_elapsed(start_tick, now_tick);
    if (elapsed >= timeout_ticks)
    {
        return 0u;
    }
    return timeout_ticks - elapsed;
}

ULONG example_cycles_to_us(ULONG start_cycle, ULONG end_cycle)
{
    ULONG delta = (ULONG)(end_cycle - start_cycle);
    ULONG freq_hz = example_platform_cycle_freq_hz();
    if (freq_hz == 0u)
    {
        return 0u;
    }
    return (ULONG)(((ULONG64)delta * 1000000ULL) / (ULONG64)freq_hz);
}
