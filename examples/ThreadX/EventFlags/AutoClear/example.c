/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 事件标志自动清除与保留模式对比示例：逐项验证 TX_OR / TX_OR_CLEAR / TX_AND /
 * TX_AND_CLEAR。
 */
#include "tx_example_common.h"

#define TAG "TX_EF_CLEAR"

#define BIT_A (1UL << 0)
#define BIT_B (1UL << 1)
#define BIT_C (1UL << 2)

static TX_EVENT_FLAGS_GROUP g_events;

static TX_THREAD g_demo_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_demo_stack[TX_EX_STACK_SMALL];

/** @brief 读取事件标志组当前 32 位标志值。
 *  @return 当前有效标志掩码。
 */
static ULONG query_current_flags(void)
{
    ULONG current = 0u;
    EXAMPLE_CHECK(tx_event_flags_info_get(&g_events, TX_NULL, &current, TX_NULL, TX_NULL, TX_NULL));
    return current;
}

/** @brief 对比演示线程：每轮依次验证 4 种获取选项对标志位保留和选择性清除的精确语义。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void demo_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    for (;;)
    {
        ULONG actual = 0u;
        ULONG after = 0u;
        ++round;

        /* 先清空全部 32 位，确保每轮从干净状态起步。 */
        EXAMPLE_CHECK(tx_event_flags_set(&g_events, 0u, TX_AND));

        /* --- 1. TX_OR（保留模式）：满足条件但不清除任何标志位 --- */
        EXAMPLE_CHECK(tx_event_flags_set(&g_events, BIT_A | BIT_B, TX_OR));
        EXAMPLE_CHECK(tx_event_flags_get(&g_events, BIT_A, TX_OR, &actual, TX_NO_WAIT));
        after = query_current_flags();
        EXAMPLE_ASSERT(actual == (BIT_A | BIT_B));
        EXAMPLE_ASSERT(after == (BIT_A | BIT_B));
        /* 因未清除，第二次立即获取 BIT_A 依然返回 TX_SUCCESS。 */
        EXAMPLE_CHECK(tx_event_flags_get(&g_events, BIT_A, TX_OR, &actual, TX_NO_WAIT));

        /* --- 2. TX_OR_CLEAR（自动清除模式）：仅清除 requested_flags，未请求的 BIT_B 保留 --- */
        EXAMPLE_CHECK(tx_event_flags_get(&g_events, BIT_A, TX_OR_CLEAR, &actual, TX_NO_WAIT));
        after = query_current_flags();
        /* actual 返回清除前的快照（0x03），清除后仅剩未请求的 BIT_B（0x02）。 */
        EXAMPLE_ASSERT(actual == (BIT_A | BIT_B));
        EXAMPLE_ASSERT(after == BIT_B);
        /* BIT_A 已被自动清除，再次非阻塞等待 BIT_A 返回 TX_NO_EVENTS。 */
        EXAMPLE_CHECK_STATUS(tx_event_flags_get(&g_events, BIT_A, TX_OR, &actual, TX_NO_WAIT),
                             TX_NO_EVENTS);

        /* --- 3. TX_AND（保留模式）：要求 BIT_A | BIT_B 均置位，获取后全部保留 --- */
        EXAMPLE_CHECK(tx_event_flags_set(&g_events, BIT_A | BIT_B | BIT_C, TX_OR));
        EXAMPLE_CHECK(tx_event_flags_get(&g_events, BIT_A | BIT_B, TX_AND, &actual, TX_NO_WAIT));
        after = query_current_flags();
        EXAMPLE_ASSERT(actual == (BIT_A | BIT_B | BIT_C));
        EXAMPLE_ASSERT(after == (BIT_A | BIT_B | BIT_C));

        /* --- 4. TX_AND_CLEAR（自动清除模式）：仅清除请求的 BIT_A | BIT_B，保留 BIT_C --- */
        EXAMPLE_CHECK(
            tx_event_flags_get(&g_events, BIT_A | BIT_B, TX_AND_CLEAR, &actual, TX_NO_WAIT));
        after = query_current_flags();
        EXAMPLE_ASSERT(actual == (BIT_A | BIT_B | BIT_C));
        EXAMPLE_ASSERT(after == BIT_C);
        EXAMPLE_CHECK_STATUS(
            tx_event_flags_get(&g_events, BIT_A | BIT_B, TX_AND, &actual, TX_NO_WAIT),
            TX_NO_EVENTS);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG,
                         "round=%lu verified TX_OR/TX_OR_CLEAR/TX_AND/TX_AND_CLEAR (rem=0x%02lx)",
                         round, after);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(500u)));
    }
}

/** @brief 创建事件标志组与对比演示线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_event_flags_create(&g_events, "clear_cmp_ef");
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_demo_thread, "ef_clear_demo", demo_thread_entry, 0u, g_demo_stack,
                            sizeof(g_demo_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
