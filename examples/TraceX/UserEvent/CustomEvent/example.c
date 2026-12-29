/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief TraceX 自定义用户事件示例：在 TX_TRACE_USER_EVENT_START..END 区间插入业务打点与参数，
 *        并演示回读载荷及按 TX_TRACE_USER_EVENTS 过滤控制。
 */
#include "tracex_example_common.h"

#define TAG "TRX_UEVT"

/* 官方规定用户自定义事件 ID 必须位于 [TX_TRACE_USER_EVENT_START(4096),
 * TX_TRACE_USER_EVENT_END(65535)]。 */
enum
{
    USER_EVT_FRAME_BEGIN = TX_TRACE_USER_EVENT_START + 0u,
    USER_EVT_ADC_SAMPLE = TX_TRACE_USER_EVENT_START + 1u,
    USER_EVT_ALARM_TRIP = TX_TRACE_USER_EVENT_START + 2u,
    USER_EVT_FRAME_END = TX_TRACE_USER_EVENT_START + 3u
};

_Static_assert(USER_EVT_FRAME_BEGIN >= TX_TRACE_USER_EVENT_START &&
                   USER_EVT_FRAME_END <= TX_TRACE_USER_EVENT_END,
               "user event ID out of ThreadX reserved range");

static _Alignas(4) UCHAR g_trace_buffer[TRACEX_EX_BUFFER_SIZE];

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[TRACEX_EX_STACK_MEDIUM];

/** @brief 演示插入携带 4 个 ULONG 参数的自定义事件、校验回读内容及验证用户事件过滤。
 *  @param thread_input 线程参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG frame_id = 0u;

    EXAMPLE_LOG_INFO(TAG, "custom user event demo started (range=%u..%u)",
                     (unsigned)TX_TRACE_USER_EVENT_START, (unsigned)TX_TRACE_USER_EVENT_END);

    for (;;)
    {
        ++frame_id;

        /* 先验证过滤。tx_trace_enable 会重新初始化缓冲区，完整业务帧留到最后采集。 */
        UINT status = tx_trace_enable(g_trace_buffer, sizeof(g_trace_buffer), TRACEX_EX_OBJ_COUNT);
        if (status == TX_NOT_DONE)
        {
            EXAMPLE_CHECK(tx_trace_disable());
            status = tx_trace_enable(g_trace_buffer, sizeof(g_trace_buffer), TRACEX_EX_OBJ_COUNT);
        }
        EXAMPLE_CHECK(status);

        EXAMPLE_CHECK(tx_trace_event_filter(TX_TRACE_USER_EVENTS));
        EXAMPLE_CHECK(tx_trace_user_event_insert(USER_EVT_FRAME_BEGIN, frame_id, 0u, 0u, 0u));
        EXAMPLE_CHECK(tx_trace_disable());
        ULONG filtered_cnt =
            tracex_example_count_range(g_trace_buffer, sizeof(g_trace_buffer),
                                       TX_TRACE_USER_EVENT_START, TX_TRACE_USER_EVENT_END);
        EXAMPLE_ASSERT(filtered_cnt == 0u);

        EXAMPLE_CHECK(tx_trace_enable(g_trace_buffer, sizeof(g_trace_buffer), TRACEX_EX_OBJ_COUNT));
        EXAMPLE_CHECK(tx_trace_event_filter(TX_TRACE_USER_EVENTS));
        EXAMPLE_CHECK(tx_trace_event_unfilter(TX_TRACE_USER_EVENTS));

        ULONG t_start = example_platform_cycle_get();
        EXAMPLE_CHECK(tx_trace_user_event_insert(USER_EVT_FRAME_BEGIN, frame_id, 4u, tx_time_get(),
                                                 0xCAFE0001UL));

        ULONG sum = 0u;
        ULONG alarms = 0u;
        for (ULONG ch = 0u; ch < 4u; ++ch)
        {
            ULONG raw = 700u + ch * 100u + (frame_id & 0x0Fu);
            ULONG filtered = (raw * 3u) / 4u;
            sum += filtered;

            EXAMPLE_CHECK(
                tx_trace_user_event_insert(USER_EVT_ADC_SAMPLE, frame_id, ch, raw, filtered));
            if (raw >= 900u)
            {
                ++alarms;
                EXAMPLE_CHECK(
                    tx_trace_user_event_insert(USER_EVT_ALARM_TRIP, frame_id, ch, raw, 900u));
            }
        }

        ULONG elapsed_us = example_cycles_to_us(t_start, example_platform_cycle_get());
        EXAMPLE_CHECK(
            tx_trace_user_event_insert(USER_EVT_FRAME_END, frame_id, sum, alarms, elapsed_us));
        EXAMPLE_CHECK(tx_trace_disable());

        /* 校验用户事件条数及最新 FRAME_END 携带的 4 个信息字段准确无误。 */
        ULONG user_total =
            tracex_example_count_range(g_trace_buffer, sizeof(g_trace_buffer),
                                       TX_TRACE_USER_EVENT_START, TX_TRACE_USER_EVENT_END);
        ULONG r1 = 0u, r2 = 0u, r3 = 0u, r4 = 0u;
        EXAMPLE_CHECK(tracex_example_find_event_info(g_trace_buffer, sizeof(g_trace_buffer),
                                                     USER_EVT_FRAME_END, &r1, &r2, &r3, &r4));
        EXAMPLE_ASSERT(user_total == (2u + 4u + alarms));
        EXAMPLE_ASSERT(alarms == 2u);
        EXAMPLE_ASSERT(tracex_example_count_field(g_trace_buffer, sizeof(g_trace_buffer),
                                                  USER_EVT_FRAME_BEGIN, 1u, frame_id) == 1u);
        EXAMPLE_ASSERT(tracex_example_count_field(g_trace_buffer, sizeof(g_trace_buffer),
                                                  USER_EVT_ADC_SAMPLE, 1u, frame_id) == 4u);
        EXAMPLE_ASSERT(tracex_example_count_field(g_trace_buffer, sizeof(g_trace_buffer),
                                                  USER_EVT_ALARM_TRIP, 1u, frame_id) == alarms);
        EXAMPLE_ASSERT(r1 == frame_id && r2 == sum && r3 == alarms && r4 == elapsed_us);

        example_platform_heartbeat(frame_id);
        EXAMPLE_LOG_INFO(TAG, "frame=%lu user_ev=%lu filtered=%lu end_info=(%lu,%lu,%lu,%lu us)",
                         frame_id, user_total, filtered_cnt, r1, r2, r3, r4);
        tracex_example_log_summary(TAG, g_trace_buffer, sizeof(g_trace_buffer));

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1200u)));
    }
}

/** @brief 创建自定义用户事件演示线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    return tx_thread_create(&g_worker_thread, "trx_uevt", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), TRACEX_PRIO_MEDIUM, TRACEX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
