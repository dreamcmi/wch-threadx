/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 多线程协同示例：采样、处理与监控三个线程通过信号量与休眠协同运行。
 */
#include "tx_example_common.h"

#define TAG "TX_SAMPLE"

static TX_THREAD g_sensor_thread;
static TX_THREAD g_process_thread;
static TX_THREAD g_monitor_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_sensor_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_process_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_monitor_stack[TX_EX_STACK_SMALL];

/* 采样线程与处理线程之间的事件同步信号量，避免轮询忙等。 */
static TX_SEMAPHORE g_sample_sem;

static volatile ULONG g_produced_count = 0u;
static volatile ULONG g_processed_count = 0u;
static volatile ULONG g_latest_sample = 0u;
static volatile ULONG g_accumulator = 0u;

/** @brief 采样线程：每 200 ms 生成一条模拟采样值并释放信号量通知处理线程。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void sensor_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(200u)));
        ULONG next = g_produced_count + 1u;
        g_latest_sample = 200u + (next % 50u);
        g_produced_count = next;
        /* 释放信号量，高优先级的处理线程将立即就绪并抢占执行。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_sample_sem));
    }
}

/** @brief 处理线程：阻塞等待采样信号量，收到新采样后完成累计计算。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void process_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        /* 无新数据时挂起等待，不消耗 CPU。 */
        EXAMPLE_CHECK(tx_semaphore_get(&g_sample_sem, TX_WAIT_FOREVER));
        g_accumulator += g_latest_sample;
        g_processed_count++;
    }
}

/** @brief 监控线程：每 600 ms 输出各线程协同统计并推进平台心跳计数。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void monitor_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG report = 0u;

    EXAMPLE_LOG_INFO(TAG, "multi-thread pipeline started");
    for (;;)
    {
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(600u)));
        ++report;
        ULONG produced = g_produced_count;
        ULONG processed = g_processed_count;
        ULONG acc = g_accumulator;
        example_platform_heartbeat(processed);
        EXAMPLE_LOG_INFO(TAG, "report=%lu produced=%lu processed=%lu acc=%lu", report, produced,
                         processed, acc);
    }
}

/** @brief 创建信号量与采样/处理/监控三个静态线程。
 *  @return TX_SUCCESS 表示全部对象创建成功。
 */
UINT example_init(void)
{
    UINT status = tx_semaphore_create(&g_sample_sem, "sample_sem", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    /* 处理线程优先级高于采样线程，确保采样释放信号量后可及时消费。 */
    status = tx_thread_create(&g_process_thread, "process", process_thread_entry, 0u,
                              g_process_stack, sizeof(g_process_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_sensor_thread, "sensor", sensor_thread_entry, 0u, g_sensor_stack,
                              sizeof(g_sensor_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                              TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_monitor_thread, "monitor", monitor_thread_entry, 0u, g_monitor_stack,
                            sizeof(g_monitor_stack), TX_EX_PRIO_LOW, TX_EX_PRIO_LOW,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
