/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief TraceX 追踪缓冲区头部解析与 .trx 导出示例：同时演示调试器内存导出与串口十六进制帧导出。
 */
#include "tracex_example_common.h"

#define TAG "TRX_EXP"

/* 设为 1 时通过串口输出完整 .trx 十六进制帧；默认 0 仅预览前 128 B 以保持串口日志简洁。 */
#ifndef TRACEX_EXPORT_FULL_UART
#define TRACEX_EXPORT_FULL_UART 0
#endif

#define USER_EVT_SNAPSHOT_MARK (TX_TRACE_USER_EVENT_START + 20u)

/* 导出符号非 static（或保持固定全局符号名）便于在 GDB/MRS3 中直接引用 g_export_trace_buffer。 */
_Alignas(4) UCHAR g_export_trace_buffer[TRACEX_EX_BUFFER_SIZE];

static TX_THREAD g_worker_thread;
static TX_THREAD g_export_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[TRACEX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_export_stack[TRACEX_EX_STACK_MEDIUM];
static TX_QUEUE g_msg_queue;
static ULONG g_msg_storage[4];
static TX_SEMAPHORE g_done_sem;

/** @brief 业务线程：接收队列消息并回复完成信号量，为 .trx 快照生成有意义的交互轨迹。
 *  @param thread_input 线程参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    for (;;)
    {
        ULONG req = 0u;
        EXAMPLE_CHECK(tx_queue_receive(&g_msg_queue, &req, TX_WAIT_FOREVER));
        (void)tx_trace_user_event_insert(USER_EVT_SNAPSHOT_MARK, req, tx_time_get(), 0u, 0u);
        EXAMPLE_CHECK(tx_semaphore_put(&g_done_sem));
    }
}

/** @brief 导出控制线程：采集窗口 -> 冻结缓冲 -> 解析头部与对象表 -> 打印调试器与串口导出帧。
 *  @param thread_input 线程参数（未使用）。
 */
static void export_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "TraceX .trx buffer inspection & export demo started");
    for (;;)
    {
        ++round;

        UINT status = tx_trace_enable(g_export_trace_buffer, sizeof(g_export_trace_buffer),
                                      TRACEX_EX_OBJ_COUNT);
        if (status == TX_NOT_DONE)
        {
            EXAMPLE_CHECK(tx_trace_disable());
            status = tx_trace_enable(g_export_trace_buffer, sizeof(g_export_trace_buffer),
                                     TRACEX_EX_OBJ_COUNT);
        }
        EXAMPLE_CHECK(status);

        /* 触发 5 次请求/应答交互，写入丰富的线程切换、队列、信号量与自定义事件。 */
        for (ULONG i = 1u; i <= 5u; ++i)
        {
            ULONG req = round * 100u + i;
            EXAMPLE_CHECK(tx_queue_send(&g_msg_queue, &req, TX_WAIT_FOREVER));
            EXAMPLE_CHECK(tx_semaphore_get(&g_done_sem, TX_WAIT_FOREVER));
            EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(15u)));
        }

        /* 导出前必须先停用追踪，保证 .trx 头部指针与环形事件区完全一致。 */
        EXAMPLE_CHECK(tx_trace_disable());

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "=== .trx snapshot #%lu ready ===", round);
        tracex_example_log_summary(TAG, g_export_trace_buffer, sizeof(g_export_trace_buffer));
        EXAMPLE_LOG_INFO(TAG, "GDB(sym): dump binary memory trace.trx &g_export_trace_buffer[0] "
                              "(&g_export_trace_buffer+1)");
        EXAMPLE_LOG_INFO(TAG, "OpenOCD:  dump_image trace.trx 0x%08lX %lu",
                         (ULONG)(uintptr_t)g_export_trace_buffer,
                         (ULONG)sizeof(g_export_trace_buffer));

        /* 打印对象注册表，方便核对 PC 端 TraceX 左侧线程/对象名称。 */
        tracex_example_log_objects(TAG, g_export_trace_buffer, sizeof(g_export_trace_buffer));

        /* 打印 .trx 二进制帧（默认预览前 128 B 头部+对象表，开启 TRACEX_EXPORT_FULL_UART=1
         * 导出全量）。 */
        ULONG dump_bytes = TRACEX_EXPORT_FULL_UART ? (ULONG)sizeof(g_export_trace_buffer) : 128u;
        tracex_example_dump_hex(TAG, g_export_trace_buffer, sizeof(g_export_trace_buffer),
                                dump_bytes);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1500u)));
    }
}

/** @brief 创建演示队列、信号量与工作/导出线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    EXAMPLE_CHECK(
        tx_queue_create(&g_msg_queue, "exp_q", TX_1_ULONG, g_msg_storage, sizeof(g_msg_storage)));
    EXAMPLE_CHECK(tx_semaphore_create(&g_done_sem, "exp_sem", 0u));

    EXAMPLE_CHECK(tx_thread_create(&g_worker_thread, "exp_work", worker_thread_entry, 0u,
                                   g_worker_stack, sizeof(g_worker_stack), TRACEX_PRIO_HIGH,
                                   TRACEX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START));
    return tx_thread_create(&g_export_thread, "trx_exp", export_thread_entry, 0u, g_export_stack,
                            sizeof(g_export_stack), TRACEX_PRIO_MEDIUM, TRACEX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
