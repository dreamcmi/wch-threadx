/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief TraceX 性能与延迟分析示例：结合自定义区间打点与高精度计数器测量周期抖动与唤醒延迟。
 */
#include "tracex_example_common.h"

#define TAG "TRX_LAT"

enum
{
    USER_EVT_JITTER_SAMPLE = TX_TRACE_USER_EVENT_START + 70u,
    USER_EVT_WAKE_LATENCY = TX_TRACE_USER_EVENT_START + 71u,
    USER_EVT_WORK_BEGIN = TX_TRACE_USER_EVENT_START + 72u,
    USER_EVT_WORK_END = TX_TRACE_USER_EVENT_START + 73u
};

#define JITTER_SAMPLES 4u
#define LAT_SAMPLES 8u

/* 20 ms 采样期还会记录节拍中断和线程切换，4 KiB 环形缓冲可能提前覆盖首批打点。 */
#if defined(WCH_RAM_KB) && (WCH_RAM_KB < 32)
#define LAT_TRACE_BYTES TRACEX_EX_BUFFER_SIZE
#else
#define LAT_TRACE_BYTES 8192u
#endif
static _Alignas(4) UCHAR g_trace_buffer[LAT_TRACE_BYTES];

static TX_THREAD g_bench_thread;
static TX_THREAD g_wakeup_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_bench_stack[TRACEX_EX_STACK_MEDIUM];
static EXAMPLE_STACK_ALIGN UCHAR g_wakeup_stack[TRACEX_EX_STACK_SMALL];

static TX_SEMAPHORE g_wake_sem;
static TX_SEMAPHORE g_ack_sem;

static volatile ULONG g_put_cycle = 0u;
static volatile ULONG g_wake_cycles = 0u;
static volatile ULONG g_wake_us = 0u;

/** @brief 模拟一段确定性算法处理区，用于演示自定义 BEGIN/END 区间耗时剖析。 */
static ULONG run_profiled_section(ULONG seed)
{
    ULONG acc = seed ^ 0x13572468UL;
    for (ULONG i = 0u; i < 128u; ++i)
    {
        acc = (acc * 17u) ^ (i + seed);
    }
    return acc;
}

/** @brief 高优先级被唤醒线程：测量从低优先级 put 到本线程恢复执行的精确延迟并记录打点。
 *  @param thread_input 线程参数（未使用）。
 */
static void wakeup_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG seq = 0u;

    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_wake_sem, TX_WAIT_FOREVER));
        ULONG now_cyc = example_platform_cycle_get();
        ++seq;

        g_wake_cycles = (ULONG)(now_cyc - g_put_cycle);
        g_wake_us = example_cycles_to_us(g_put_cycle, now_cyc);
        EXAMPLE_CHECK(
            tx_trace_user_event_insert(USER_EVT_WAKE_LATENCY, seq, g_wake_cycles, g_wake_us, 0u));

        EXAMPLE_CHECK(tx_semaphore_put(&g_ack_sem));
    }
}

/** @brief 性能剖析协调线程：在同一 .trx 窗口内完成周期抖动、信号量唤醒延迟与算法区间打点。
 *  @param thread_input 线程参数（未使用）。
 */
static void bench_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    const ULONG target_period_ms = 5u;
    const ULONG target_period_ticks = example_ms_to_ticks(target_period_ms);
    const ULONG ideal_period_us = target_period_ms * 1000u;
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "TraceX latency & jitter profiling demo started (freq=%lu Hz)",
                     example_platform_cycle_freq_hz());

    for (;;)
    {
        ++round;

        UINT status = tx_trace_enable(g_trace_buffer, sizeof(g_trace_buffer), TRACEX_EX_OBJ_COUNT);
        if (status == TX_NOT_DONE)
        {
            EXAMPLE_CHECK(tx_trace_disable());
            status = tx_trace_enable(g_trace_buffer, sizeof(g_trace_buffer), TRACEX_EX_OBJ_COUNT);
        }
        EXAMPLE_CHECK(status);
#if defined(WCH_RAM_KB) && (WCH_RAM_KB < 32)
        /* 小容量目标沿用公共缓冲区，每轮启用后过滤高频事件，保留全部用户打点。 */
        EXAMPLE_CHECK(tx_trace_event_filter(TX_TRACE_INTERNAL_EVENTS | TX_TRACE_SEMAPHORE_EVENTS));
#endif

        /* 1. 周期休眠唤醒抖动采样（4 次 x 5 ms） */
        ULONG max_jitter_us = 0u;
        ULONG prev_cyc = example_platform_cycle_get();
        for (UINT i = 0u; i < JITTER_SAMPLES; ++i)
        {
            EXAMPLE_CHECK(tx_thread_sleep(target_period_ticks));
            ULONG cur_cyc = example_platform_cycle_get();
            ULONG actual_us = example_cycles_to_us(prev_cyc, cur_cyc);
            prev_cyc = cur_cyc;

            ULONG jitter_us = (actual_us >= ideal_period_us) ? (actual_us - ideal_period_us)
                                                             : (ideal_period_us - actual_us);
            if (jitter_us > max_jitter_us)
            {
                max_jitter_us = jitter_us;
            }
            EXAMPLE_CHECK(tx_trace_user_event_insert(USER_EVT_JITTER_SAMPLE, i + 1u, actual_us,
                                                     jitter_us, 0u));
        }

        /* 2. 高优先级信号量唤醒延迟统计（LAT_SAMPLES 次） */
        ULONG wake_sum_cyc = 0u;
        ULONG wake_min_cyc = 0xFFFFFFFFUL;
        ULONG wake_max_cyc = 0u;
        ULONG wake_max_us = 0u;
        for (UINT i = 0u; i < LAT_SAMPLES; ++i)
        {
            g_put_cycle = example_platform_cycle_get();
            EXAMPLE_CHECK(tx_semaphore_put(&g_wake_sem));
            EXAMPLE_CHECK(tx_semaphore_get(&g_ack_sem, TX_WAIT_FOREVER));

            ULONG cyc = g_wake_cycles;
            wake_sum_cyc += cyc;
            if (cyc < wake_min_cyc)
            {
                wake_min_cyc = cyc;
            }
            if (cyc > wake_max_cyc)
            {
                wake_max_cyc = cyc;
            }
            if (g_wake_us > wake_max_us)
            {
                wake_max_us = g_wake_us;
            }
        }

        /* 3. 自定义业务区间（WORK_BEGIN ~ WORK_END）精确打点 */
        ULONG w0 = example_platform_cycle_get();
        EXAMPLE_CHECK(tx_trace_user_event_insert(USER_EVT_WORK_BEGIN, round, w0, 0u, 0u));
        ULONG digest = run_profiled_section(round);
        ULONG w1 = example_platform_cycle_get();
        ULONG work_cyc = (ULONG)(w1 - w0);
        ULONG work_us = example_cycles_to_us(w0, w1);
        EXAMPLE_CHECK(
            tx_trace_user_event_insert(USER_EVT_WORK_END, round, work_cyc, work_us, digest));

        EXAMPLE_CHECK(tx_trace_disable());

        ULONG wake_avg_cyc = wake_sum_cyc / LAT_SAMPLES;
        /* 分项核对冻结快照，避免重复事件掩盖另一类打点丢失。 */
        ULONG jitter_marks = tracex_example_count_event(g_trace_buffer, sizeof(g_trace_buffer),
                                                        USER_EVT_JITTER_SAMPLE);
        ULONG wake_marks = tracex_example_count_event(g_trace_buffer, sizeof(g_trace_buffer),
                                                      USER_EVT_WAKE_LATENCY);
        ULONG starts =
            tracex_example_count_event(g_trace_buffer, sizeof(g_trace_buffer), USER_EVT_WORK_BEGIN);
        ULONG ends =
            tracex_example_count_event(g_trace_buffer, sizeof(g_trace_buffer), USER_EVT_WORK_END);
        EXAMPLE_ASSERT(jitter_marks == JITTER_SAMPLES);
        EXAMPLE_ASSERT(wake_marks == LAT_SAMPLES);
        EXAMPLE_ASSERT(starts == 1u && ends == 1u);
        ULONG marks = jitter_marks + wake_marks + starts + ends;

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(
            TAG, "round=%lu jitter_max=%lu us wake(min/avg/max=%lu/%lu/%lu cyc, max=%lu us)", round,
            max_jitter_us, wake_min_cyc, wake_avg_cyc, wake_max_cyc, wake_max_us);
        EXAMPLE_LOG_INFO(TAG, "round=%lu work=%lu cyc (%lu us) marks=%lu", round, work_cyc, work_us,
                         marks);
        tracex_example_log_summary(TAG, g_trace_buffer, sizeof(g_trace_buffer));

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1500u)));
    }
}

/** @brief 创建双信号量以及高优先级唤醒线程与测量协调线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    EXAMPLE_CHECK(tx_semaphore_create(&g_wake_sem, "lat_wake", 0u));
    EXAMPLE_CHECK(tx_semaphore_create(&g_ack_sem, "lat_ack", 0u));

    EXAMPLE_CHECK(tx_thread_create(&g_wakeup_thread, "lat_hi", wakeup_thread_entry, 0u,
                                   g_wakeup_stack, sizeof(g_wakeup_stack), TRACEX_PRIO_HIGHEST,
                                   TRACEX_PRIO_HIGHEST, TX_NO_TIME_SLICE, TX_AUTO_START));
    return tx_thread_create(&g_bench_thread, "lat_ctrl", bench_thread_entry, 0u, g_bench_stack,
                            sizeof(g_bench_stack), TRACEX_PRIO_MEDIUM, TRACEX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
