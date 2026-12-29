/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 多事件位 OR 组合等待示例：单线程监听多个独立事件源，任意事件到达即立即响应。
 */
#include "tx_example_common.h"

#define TAG "TX_EF_OR"

/* 三个不同事件源各自占用独立的事件位。 */
#define EVT_RX_FRAME (1UL << 0)
#define EVT_KEY_PRESS (1UL << 1)
#define EVT_ALARM (1UL << 2)
#define EVT_ANY_SOURCE (EVT_RX_FRAME | EVT_KEY_PRESS | EVT_ALARM)

static TX_EVENT_FLAGS_GROUP g_input_events;

static TX_THREAD g_handler_thread;
static TX_THREAD g_uart_sim_thread;
static TX_THREAD g_panel_sim_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_handler_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_uart_sim_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_panel_sim_stack[TX_EX_STACK_SMALL];

/** @brief 串口事件模拟线程：每 280 ms 触发一次数据帧到达事件。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void uart_sim_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(280u)));
        EXAMPLE_CHECK(tx_event_flags_set(&g_input_events, EVT_RX_FRAME, TX_OR));
    }
}

/** @brief 面板事件模拟线程：每 430 ms 交替触发按键事件与告警事件。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void panel_sim_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG toggle = 0u;

    for (;;)
    {
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(430u)));
        ULONG bit = ((toggle & 1u) == 0u) ? EVT_KEY_PRESS : EVT_ALARM;
        ++toggle;
        EXAMPLE_CHECK(tx_event_flags_set(&g_input_events, bit, TX_OR));
    }
}

/** @brief 统一事件处理线程（高优先级）：使用 TX_OR 监听任意输入源并按位分发处理。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void handler_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG rx_cnt = 0u;
    ULONG key_cnt = 0u;
    ULONG alarm_cnt = 0u;
    ULONG total = 0u;

    EXAMPLE_LOG_INFO(TAG, "handler waiting on TX_OR mask=0x%08lx", EVT_ANY_SOURCE);
    for (;;)
    {
        ULONG actual = 0u;

        /* TX_OR 表示只要 EVT_ANY_SOURCE 中任意 1 位置 1 即唤醒。
           此处演示先以 TX_OR 观察，再仅清除已观察到的位；在有 ISR 高频置位的实际场景中，
           建议直接使用 TX_OR_CLEAR 原子完成读取并清除，避免丢失期间重复到达的同位事件。 */
        EXAMPLE_CHECK(
            tx_event_flags_get(&g_input_events, EVT_ANY_SOURCE, TX_OR, &actual, TX_WAIT_FOREVER));

        ULONG matched = actual & EVT_ANY_SOURCE;
        EXAMPLE_ASSERT(matched != 0u);
        EXAMPLE_CHECK(tx_event_flags_set(&g_input_events, ~matched, TX_AND));

        /* 用独立的 if 逐位判断而非 else if，确保同时到达的多个事件都能得到处理。 */
        if ((matched & EVT_RX_FRAME) != 0u)
        {
            ++rx_cnt;
            ++total;
        }
        if ((matched & EVT_KEY_PRESS) != 0u)
        {
            ++key_cnt;
            ++total;
        }
        if ((matched & EVT_ALARM) != 0u)
        {
            ++alarm_cnt;
            ++total;
        }

        example_platform_heartbeat(total);
        EXAMPLE_LOG_INFO(TAG, "matched=0x%02lx -> rx=%lu key=%lu alarm=%lu total=%lu", matched,
                         rx_cnt, key_cnt, alarm_cnt, total);
    }
}

/** @brief 创建事件标志组以及统一事件处理线程和两个事件源线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_event_flags_create(&g_input_events, "or_events");
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_handler_thread, "ef_or_hdl", handler_entry, 0u, g_handler_stack,
                              sizeof(g_handler_stack), TX_EX_PRIO_HIGH, TX_EX_PRIO_HIGH,
                              TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_uart_sim_thread, "ef_or_uart", uart_sim_entry, 0u,
                              g_uart_sim_stack, sizeof(g_uart_sim_stack), TX_EX_PRIO_MEDIUM,
                              TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_panel_sim_thread, "ef_or_panel", panel_sim_entry, 0u,
                            g_panel_sim_stack, sizeof(g_panel_sim_stack), TX_EX_PRIO_LOW,
                            TX_EX_PRIO_LOW, TX_NO_TIME_SLICE, TX_AUTO_START);
}
