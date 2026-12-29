/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief TraceX 基础示例：追踪缓冲区初始化、tx_trace_enable() 启用与 tx_trace_disable() 冻结停止。
 */
#include "tracex_example_common.h"

#define TAG "TRX_EN"

/* 应用显式拥有的 4 字节对齐静态追踪缓冲区；导出整块内存即可生成 PC 端 TraceX .trx 文件。 */
static _Alignas(4) UCHAR g_trace_buffer[TRACEX_EX_BUFFER_SIZE];

static TX_THREAD g_ctrl_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_ctrl_stack[TRACEX_EX_STACK_MEDIUM];
static TX_SEMAPHORE g_demo_sem;

/** @brief 演示显式启用追踪、采集业务事件、停用冻结缓冲区及校验幂等错误码。
 *  @param thread_input 线程参数（未使用）。
 */
static void ctrl_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "ThreadX Event Trace enable/disable demo started");
    for (;;)
    {
        ++round;

        /* 1. 显式调用 tx_trace_enable() 初始化文件头、登记现有内核对象并开启记录。 */
        UINT status = tx_trace_enable(g_trace_buffer, sizeof(g_trace_buffer), TRACEX_EX_OBJ_COUNT);
        if (status == TX_NOT_DONE)
        {
            /* 若构建时额外启用了 -DWCH_TRACE=ON，端口层已先启追踪；停用后改用本例缓冲。 */
            EXAMPLE_CHECK(tx_trace_disable());
            status = tx_trace_enable(g_trace_buffer, sizeof(g_trace_buffer), TRACEX_EX_OBJ_COUNT);
        }
        EXAMPLE_CHECK(status);

        /* 已启用状态下重复调用 tx_trace_enable() 应返回 TX_NOT_DONE。 */
        EXAMPLE_CHECK_STATUS(
            tx_trace_enable(g_trace_buffer, sizeof(g_trace_buffer), TRACEX_EX_OBJ_COUNT),
            TX_NOT_DONE);

        /* 2. 执行若干典型内核调用，在缓冲区中留下可观察的追踪事件。 */
#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 16)
        /* 最小缓冲仅有 34 个槽，保留信号量和休眠 API，滤除节拍和调度内部事件。 */
        EXAMPLE_CHECK(tx_trace_event_filter(TX_TRACE_INTERNAL_EVENTS));
#endif
        for (UINT i = 0u; i < 6u; ++i)
        {
            EXAMPLE_CHECK(tx_semaphore_put(&g_demo_sem));
            EXAMPLE_CHECK(tx_semaphore_get(&g_demo_sem, TX_WAIT_FOREVER));
            EXAMPLE_CHECK(tx_thread_sleep(1u));
        }

        /* 3. 调用 tx_trace_disable() 冻结缓冲区，确保导出前不再被新事件覆写。 */
        EXAMPLE_CHECK(tx_trace_disable());
        /* 已停止状态下再次调用 tx_trace_disable() 应返回 TX_NOT_DONE。 */
        EXAMPLE_CHECK_STATUS(tx_trace_disable(), TX_NOT_DONE);

        tracex_example_stats_t frozen_before;
        EXAMPLE_CHECK(
            tracex_example_inspect(g_trace_buffer, sizeof(g_trace_buffer), &frozen_before));
        EXAMPLE_ASSERT(frozen_before.header_id == TX_TRACE_VALID);
        EXAMPLE_ASSERT(frozen_before.valid_events > 0u &&
                       frozen_before.valid_events < frozen_before.event_capacity);
        ULONG puts = tracex_example_count_event(g_trace_buffer, sizeof(g_trace_buffer),
                                                TX_TRACE_SEMAPHORE_PUT);
        EXAMPLE_ASSERT(puts == 6u);
        EXAMPLE_ASSERT(tracex_example_count_event(g_trace_buffer, sizeof(g_trace_buffer),
                                                  TX_TRACE_SEMAPHORE_GET) == 6u);
        EXAMPLE_ASSERT(tracex_example_count_event(g_trace_buffer, sizeof(g_trace_buffer),
                                                  TX_TRACE_THREAD_SLEEP) == 6u);

        /* 4. 停止状态下继续调用内核 API，验证冻结缓冲区内容与校验和不再变化。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_demo_sem));
        EXAMPLE_CHECK(tx_semaphore_get(&g_demo_sem, TX_WAIT_FOREVER));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(50u)));

        tracex_example_stats_t frozen_after;
        EXAMPLE_CHECK(
            tracex_example_inspect(g_trace_buffer, sizeof(g_trace_buffer), &frozen_after));
        EXAMPLE_ASSERT(frozen_after.checksum_fnv1a == frozen_before.checksum_fnv1a);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu frozen_verified=YES sem_puts=%lu", round, puts);
        tracex_example_log_summary(TAG, g_trace_buffer, sizeof(g_trace_buffer));

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(800u)));
    }
}

/** @brief 创建演示信号量与追踪控制线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    EXAMPLE_CHECK(tx_semaphore_create(&g_demo_sem, "demo_sem", 0u));
    return tx_thread_create(&g_ctrl_thread, "trx_ctrl", ctrl_thread_entry, 0u, g_ctrl_stack,
                            sizeof(g_ctrl_stack), TRACEX_PRIO_MEDIUM, TRACEX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
