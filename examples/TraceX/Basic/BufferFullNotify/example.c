/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief TraceX 追踪缓冲区满回调通知示例：使用 tx_trace_buffer_full_notify()
 * 统计回绕并实现满即冻结。
 */
#include "tracex_example_common.h"

#define TAG "TRX_FULL"

/* 选用紧凑缓冲区大小以快速观察多次写满回绕（仍满足头部+对象表+事件区最低要求）。 */
#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 8)
#define FULL_DEMO_BUF_SIZE 1536u
#else
#define FULL_DEMO_BUF_SIZE 2048u
#endif
#define FULL_DEMO_OBJ_COUNT 8u
#define FULL_FREEZE_WRAP_TARGET 3u
#define USER_EVT_BURST (TX_TRACE_USER_EVENT_START + 1u)

static _Alignas(4) UCHAR g_trace_buffer[FULL_DEMO_BUF_SIZE];

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[TRACEX_EX_STACK_MEDIUM];

static volatile ULONG g_full_callbacks = 0u;
static volatile ULONG g_last_full_buf_addr = 0u;
static volatile UINT g_freeze_on_target = 1u;
static volatile UINT g_frozen_by_cb = 0u;

/** @brief 追踪缓冲区写满回绕回调。
 *  @param buffer 写满的追踪缓冲区首地址（即 TX_TRACE_HEADER 指针）。
 *  @details 本回调在内核写入事件的关中断路径（甚至 ISR 中）被直接调用，
 *           严禁阻塞或输出日志！仅允许记录状态、切换双缓冲或调用 tx_trace_disable() 冻结现场。
 */
static void on_trace_buffer_full(VOID *buffer)
{
    ++g_full_callbacks;
    g_last_full_buf_addr = (ULONG)(uintptr_t)buffer;

    /* 前两次允许环形覆写，第 3 次写满时立即停用追踪，演示“满即冻结抓取”模式。 */
    if (g_freeze_on_target != 0u && g_full_callbacks >= FULL_FREEZE_WRAP_TARGET)
    {
        g_frozen_by_cb = 1u;
        (void)tx_trace_disable();
    }
}

/** @brief 持续注入轻量用户事件直至触发指定次数的缓冲区满回调，随后校验并汇报结果。
 *  @param thread_input 线程参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "trace buffer-full notify demo started (buf=%u B, freeze_at=%u wraps)",
                     (unsigned)sizeof(g_trace_buffer), FULL_FREEZE_WRAP_TARGET);

    for (;;)
    {
        ++round;
        g_full_callbacks = 0u;
        g_last_full_buf_addr = 0u;
        g_frozen_by_cb = 0u;
        g_freeze_on_target = 1u;

        /* 先注册满回调通知，再启用追踪缓冲区。 */
        EXAMPLE_CHECK(tx_trace_buffer_full_notify(on_trace_buffer_full));

        UINT status = tx_trace_enable(g_trace_buffer, sizeof(g_trace_buffer), FULL_DEMO_OBJ_COUNT);
        if (status == TX_NOT_DONE)
        {
            EXAMPLE_CHECK(tx_trace_disable());
            status = tx_trace_enable(g_trace_buffer, sizeof(g_trace_buffer), FULL_DEMO_OBJ_COUNT);
        }
        EXAMPLE_CHECK(status);

        /* 连续插入用户事件推动环形缓冲快速写满；一旦回调调用 tx_trace_disable()，
           后续 tx_trace_user_event_insert() 会返回 TX_NOT_DONE 并自然结束循环。 */
        ULONG inserted = 0u;
        while (g_frozen_by_cb == 0u && inserted < 5000u)
        {
            UINT ins_st = tx_trace_user_event_insert(USER_EVT_BURST, round, inserted,
                                                     g_full_callbacks, tx_time_get());
            if (ins_st == TX_NOT_DONE)
            {
                break;
            }
            EXAMPLE_CHECK(ins_st);
            ++inserted;
        }

        EXAMPLE_ASSERT(g_full_callbacks == FULL_FREEZE_WRAP_TARGET);
        EXAMPLE_ASSERT(g_last_full_buf_addr == (ULONG)(uintptr_t)g_trace_buffer);
        EXAMPLE_ASSERT(g_frozen_by_cb == 1u);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu wraps=%lu inserted=%lu cb_buf=0x%08lX frozen=YES", round,
                         g_full_callbacks, inserted, g_last_full_buf_addr);
        tracex_example_log_summary(TAG, g_trace_buffer, sizeof(g_trace_buffer));

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 创建缓冲区满通知演示线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    return tx_thread_create(&g_worker_thread, "trx_full", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), TRACEX_PRIO_MEDIUM, TRACEX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
