/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX
 * 单一事件标志位示例：演示事件标志组创建、单位置位（TX_OR）与等待清除（TX_OR_CLEAR）。
 */
#include "tx_example_common.h"

#define TAG "TX_EF_SINGLE"

/* 使用位 0 表示单次数据就绪事件。 */
#define EVT_DATA_READY (1UL << 0)

static TX_EVENT_FLAGS_GROUP g_events;

static TX_THREAD g_trigger_thread;
static TX_THREAD g_waiter_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_trigger_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_waiter_stack[TX_EX_STACK_SMALL];

/** @brief 触发线程：每 400 ms 置位单一事件标志，通知等待线程执行处理。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void trigger_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG count = 0u;

    EXAMPLE_LOG_INFO(TAG, "trigger thread started");
    for (;;)
    {
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(400u)));
        ++count;

        /* 使用 TX_OR 置位目标比特，不影响同一事件组中的其余 31 个标志位。 */
        EXAMPLE_CHECK(tx_event_flags_set(&g_events, EVT_DATA_READY, TX_OR));
        EXAMPLE_LOG_INFO(TAG, "triggered EVT_DATA_READY count=%lu", count);
    }
}

/** @brief 等待线程（高优先级）：阻塞等待单一事件位到达并在唤醒时原子清除该位。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void waiter_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG handled = 0u;

    EXAMPLE_LOG_INFO(TAG, "waiter thread waiting for EVT_DATA_READY");
    for (;;)
    {
        ULONG actual_flags = 0u;
        ULONG remaining_flags = 0u;

        /* TX_OR_CLEAR 满足条件后在关中断保护下自动清除请求的位，并返回清除前的标志快照。 */
        EXAMPLE_CHECK(tx_event_flags_get(&g_events, EVT_DATA_READY, TX_OR_CLEAR, &actual_flags,
                                         TX_WAIT_FOREVER));
        EXAMPLE_ASSERT((actual_flags & EVT_DATA_READY) != 0u);

        /* 查询当前残留标志位，确认 EVT_DATA_READY 已被自动清零。 */
        EXAMPLE_CHECK(tx_event_flags_info_get(&g_events, TX_NULL, &remaining_flags, TX_NULL,
                                              TX_NULL, TX_NULL));
        EXAMPLE_ASSERT((remaining_flags & EVT_DATA_READY) == 0u);

        ++handled;
        example_platform_heartbeat(handled);
        EXAMPLE_LOG_INFO(TAG, "woke handled=%lu actual=0x%08lx after_clear=0x%08lx", handled,
                         actual_flags, remaining_flags);
    }
}

/** @brief 创建事件标志组以及等待/触发线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_event_flags_create(&g_events, "single_ef");
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_waiter_thread, "ef_waiter", waiter_thread_entry, 0u,
                              g_waiter_stack, sizeof(g_waiter_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_trigger_thread, "ef_trigger", trigger_thread_entry, 0u,
                            g_trigger_stack, sizeof(g_trigger_stack), TX_EX_PRIO_MEDIUM,
                            TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
}
