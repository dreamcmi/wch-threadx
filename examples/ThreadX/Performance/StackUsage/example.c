/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 多线程栈使用率与最高水位统计示例：基于 TX_STACK_FILL(0xEF) 扫描。
 */
#include "tx_example_common.h"

#define TAG "TX_STACK"

static TX_THREAD g_light_thread;
static TX_THREAD g_deep_thread;
static TX_THREAD g_monitor_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_light_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_deep_stack[TX_EX_STACK_MEDIUM];
static EXAMPLE_STACK_ALIGN UCHAR g_monitor_stack[TX_EX_STACK_MEDIUM];

static volatile ULONG g_light_work = 0u;
static volatile ULONG g_deep_work = 0u;
static volatile ULONG g_base_used = 0u;
static volatile ULONG g_deep_used = 0u;
static volatile UINT g_depth = 0u;

/** @brief 受控递归函数：用于安全制造可复现的额外栈深，便于观察高水位抬升。
 *  @param depth 剩余递归层数。
 *  @param seed 输入种子。
 *  @return 折叠计算结果（防止被编译器优化掉局部栈数组）。
 */
static __attribute__((noinline)) ULONG consume_controlled_stack(UINT depth, ULONG seed)
{
    volatile UCHAR frame_buf[24];
    ULONG acc = seed;

    for (UINT i = 0u; i < sizeof(frame_buf); ++i)
    {
        frame_buf[i] = (UCHAR)((seed + i + depth) & 0xFFu);
        acc += frame_buf[i];
    }

    if (depth > 1u)
    {
        acc ^= consume_controlled_stack(depth - 1u, acc + 1u);
    }
    else
    {
        /* 在各层局部数组仍存活时保存线程现场，和无递归时的同一休眠路径比较。 */
        EXAMPLE_CHECK(tx_thread_sleep(1u));
    }
    return acc ^ frame_buf[0];
}

/** @brief 轻量线程：仅维护简单循环变量，栈高水位保持在较低水平。
 *  @param thread_input 线程参数（未使用）。
 */
static void light_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    for (;;)
    {
        ++g_light_work;
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(150u)));
    }
}

/** @brief 深调用链线程：随轮次逐步增加受控递归深度，演示历史最高栈水位单调抬升。
 *  @param thread_input 线程参数（未使用）。
 */
static void deep_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    const UINT max_depth = (sizeof(g_deep_stack) >= 1024u) ? 4u : 2u;
    UINT cur_depth = 1u;

    EXAMPLE_CHECK(tx_thread_sleep(1u));
    g_base_used = tx_example_stack_high_water(&g_deep_thread);
    for (;;)
    {
        g_deep_work = consume_controlled_stack(cur_depth, g_deep_work + 1u);
        ULONG used = tx_example_stack_high_water(&g_deep_thread);
        EXAMPLE_ASSERT(used >= g_deep_used && used >= g_base_used);
        g_deep_used = used;
        g_depth = cur_depth;
        if (cur_depth < max_depth)
        {
            ++cur_depth;
        }
        else
        {
            EXAMPLE_ASSERT(used > g_base_used);
        }
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(400u)));
    }
}

/** @brief 打印单个线程的栈总容量、最高已用字节数、剩余安全裕量及使用率百分比。
 *  @param thread 目标线程控制块。
 */
static void report_one_stack(const TX_THREAD *thread)
{
    ULONG total = thread->tx_thread_stack_size;
    ULONG used = tx_example_stack_high_water(thread);
    ULONG free_bytes = (used <= total) ? (total - used) : 0u;
    ULONG pct = (total != 0u) ? ((used * 100u) / total) : 0u;

    EXAMPLE_ASSERT(used > 0u && used <= total);
    EXAMPLE_LOG_INFO(TAG, "  %s: used=%4lu / %4lu B (%2lu%%) free=%lu B",
                     thread->tx_thread_name ? thread->tx_thread_name : "?", used, total, pct,
                     free_bytes);
}

/** @brief 栈水位监控线程：每 500 ms 扫描所有应用线程的 0xEF 哨兵区域并输出报表。
 *  @param thread_input 线程参数（未使用）。
 */
static void monitor_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "stack high-water monitor started (fill=0x%02X)",
                     (unsigned)TX_STACK_FILL);
    for (;;)
    {
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(500u)));
        ++round;
        example_platform_heartbeat(round);

        EXAMPLE_LOG_INFO(TAG, "=== stack usage #%lu ===", round);
        EXAMPLE_LOG_INFO(TAG, "  depth=%u baseline=%lu B peak=%lu B", g_depth, g_base_used,
                         g_deep_used);
        report_one_stack(&g_light_thread);
        report_one_stack(&g_deep_thread);
        report_one_stack(&g_monitor_thread);
    }
}

/** @brief 创建轻量线程、受控深栈线程和栈监控线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    EXAMPLE_CHECK(tx_thread_create(&g_light_thread, "light", light_thread_entry, 0u, g_light_stack,
                                   sizeof(g_light_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                                   TX_NO_TIME_SLICE, TX_AUTO_START));
    EXAMPLE_CHECK(tx_thread_create(&g_deep_thread, "deep", deep_thread_entry, 0u, g_deep_stack,
                                   sizeof(g_deep_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                                   TX_NO_TIME_SLICE, TX_AUTO_START));
    return tx_thread_create(&g_monitor_thread, "monitor", monitor_thread_entry, 0u, g_monitor_stack,
                            sizeof(g_monitor_stack), TX_EX_PRIO_LOW, TX_EX_PRIO_LOW,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
