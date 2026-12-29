/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 多事件位 AND 组合等待示例：仅当全部依赖条件同时满足（TX_AND）时才唤醒汇总线程。
 */
#include "tx_example_common.h"

#define TAG "TX_EF_AND"

/* 三个传感子系统的完成标志位。 */
#define EVT_TEMP_OK (1UL << 0)
#define EVT_HUMI_OK (1UL << 1)
#define EVT_PRES_OK (1UL << 2)
#define EVT_ALL_SENSORS (EVT_TEMP_OK | EVT_HUMI_OK | EVT_PRES_OK)

/* 每轮开始采样触发位，用于让两个采集线程无漂移地按轮协同。 */
#define EVT_START_A (1UL << 8)
#define EVT_START_B (1UL << 9)

static TX_EVENT_FLAGS_GROUP g_sensor_events;

static TX_THREAD g_aggregator_thread;
static TX_THREAD g_sensor_a_thread;
static TX_THREAD g_sensor_b_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_aggregator_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_sensor_a_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_sensor_b_stack[TX_EX_STACK_SMALL];

/** @brief 传感器线程 A：分步完成温度与湿度采集（分别在第 120 ms 与第 240 ms 置位）。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void sensor_a_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        ULONG actual = 0u;
        EXAMPLE_CHECK(tx_event_flags_get(&g_sensor_events, EVT_START_A, TX_OR_CLEAR, &actual,
                                         TX_WAIT_FOREVER));

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(120u)));
        EXAMPLE_CHECK(tx_event_flags_set(&g_sensor_events, EVT_TEMP_OK, TX_OR));
        EXAMPLE_LOG_INFO(TAG, "sensor A set TEMP (1/3)");

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(120u)));
        EXAMPLE_CHECK(tx_event_flags_set(&g_sensor_events, EVT_HUMI_OK, TX_OR));
        EXAMPLE_LOG_INFO(TAG, "sensor A set HUMI (2/3)");
    }
}

/** @brief 传感器线程 B：较慢的气压采集（第 360 ms 置位，补齐最后一个 AND 条件）。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void sensor_b_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        ULONG actual = 0u;
        EXAMPLE_CHECK(tx_event_flags_get(&g_sensor_events, EVT_START_B, TX_OR_CLEAR, &actual,
                                         TX_WAIT_FOREVER));

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(360u)));
        EXAMPLE_CHECK(tx_event_flags_set(&g_sensor_events, EVT_PRES_OK, TX_OR));
        EXAMPLE_LOG_INFO(TAG, "sensor B set PRES (3/3)");
    }
}

/** @brief 汇总线程（高优先级）：使用 TX_AND 等待三个事件位全部置位，再显式清除并进入下一轮。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void aggregator_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    for (;;)
    {
        ULONG actual = 0u;
        ++round;
        ULONG t0 = tx_time_get();

        /* 触发两个采集线程同步开始本轮采样。 */
        EXAMPLE_CHECK(tx_event_flags_set(&g_sensor_events, EVT_START_A | EVT_START_B, TX_OR));

        /* TX_AND 要求 EVT_ALL_SENSORS 的全部 3 个比特同时为 1 才会解除挂起；
           仅温度或湿度到达时本线程不会提前唤醒。 */
        EXAMPLE_CHECK(tx_event_flags_get(&g_sensor_events, EVT_ALL_SENSORS, TX_AND, &actual,
                                         TX_WAIT_FOREVER));
        EXAMPLE_ASSERT((actual & EVT_ALL_SENSORS) == EVT_ALL_SENSORS);

        ULONG elapsed_ms = example_ticks_to_ms(example_ticks_elapsed(t0, tx_time_get()));

        /* 由于上面使用了不自动清除的 TX_AND，此处用 tx_event_flags_set(..., TX_AND) 显式清零这 3
         * 位。 */
        EXAMPLE_CHECK(tx_event_flags_set(&g_sensor_events, ~EVT_ALL_SENSORS, TX_AND));

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu ALL 3 sensors ready (flags=0x%08lx) in %lu ms", round,
                         actual, elapsed_ms);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(200u)));
    }
}

/** @brief 创建事件标志组及汇总/采集线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_event_flags_create(&g_sensor_events, "and_events");
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_aggregator_thread, "ef_agg", aggregator_entry, 0u,
                              g_aggregator_stack, sizeof(g_aggregator_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_sensor_a_thread, "ef_sens_a", sensor_a_entry, 0u, g_sensor_a_stack,
                              sizeof(g_sensor_a_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                              TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_sensor_b_thread, "ef_sens_b", sensor_b_entry, 0u, g_sensor_b_stack,
                            sizeof(g_sensor_b_stack), TX_EX_PRIO_LOW, TX_EX_PRIO_LOW,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
