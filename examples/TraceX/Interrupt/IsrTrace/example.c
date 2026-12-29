/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief TraceX 中断事件追踪示例：捕获真实 PFIC 软中断进出（ISR Enter/Exit）与 ISR 唤醒线程序列。
 */
#include "tracex_example_common.h"

#define TAG "TRX_ISR"

/* 自定义子中断逻辑编号，用于显式演示可移植的 tx_trace_isr_enter_insert/exit_insert API。 */
#define APP_SWI_TRACE_ID 140UL
#define HW_SWI_TRACE_ID 14UL
#define USER_EVT_ISR_WAKE (TX_TRACE_USER_EVENT_START + 60u)

static _Alignas(4) UCHAR g_trace_buffer[TRACEX_EX_BURST_SIZE];

static TX_THREAD g_ctrl_thread;
static TX_THREAD g_handler_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_ctrl_stack[TRACEX_EX_STACK_MEDIUM];
static EXAMPLE_STACK_ALIGN UCHAR g_handler_stack[TRACEX_EX_STACK_SMALL];

static TX_SEMAPHORE g_isr_sem;
static TX_SEMAPHORE g_handled_sem;

static volatile ULONG g_isr_seq = 0u;
static volatile ULONG g_isr_cycle = 0u;
static volatile ULONG g_last_wake_us = 0u;

/** @brief 真实硬件 PFIC 软中断回调（经 WCH_THREADX_IRQ 进入）。
 *  @details WCH 青稞端口的 wch_irq_dispatch() 已自动按真实硬件 mcause 中断号（14）记录
 *           ISR Enter/Exit；此处额外配对调用官方 tx_trace_isr_enter_insert / exit_insert，
 *           演示跨平台显式标记中断服务范围的标准用法。ISR 内严禁阻塞或输出日志。
 */
static void trace_swi_handler(void)
{
    tx_trace_isr_enter_insert(APP_SWI_TRACE_ID);

    g_isr_cycle = example_platform_cycle_get();
    ++g_isr_seq;
    (void)tx_trace_user_event_insert(USER_EVT_ISR_WAKE, g_isr_seq, g_isr_cycle, 0u, 0u);
    (void)tx_semaphore_put(&g_isr_sem);

    tx_trace_isr_exit_insert(APP_SWI_TRACE_ID);
}

/** @brief 高优先级中断后半部线程：被软中断释放信号量后立即抢占执行。
 *  @param thread_input 线程参数（未使用）。
 */
static void handler_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_isr_sem, TX_WAIT_FOREVER));
        g_last_wake_us = example_cycles_to_us(g_isr_cycle, example_platform_cycle_get());
        EXAMPLE_CHECK(tx_semaphore_put(&g_handled_sem));
    }
}

/** @brief 控制线程：启用追踪、触发 4 次硬件软中断并等待后半部完成，随后冻结缓冲分析 ISR 事件。
 *  @param thread_input 线程参数（未使用）。
 */
static void ctrl_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    EXAMPLE_LOG_INFO(TAG, "hardware SWI ISR trace demo started");
    for (;;)
    {
        ++round;
        ULONG seq_before = g_isr_seq;

        UINT status = tx_trace_enable(g_trace_buffer, sizeof(g_trace_buffer), TRACEX_EX_OBJ_COUNT);
        if (status == TX_NOT_DONE)
        {
            EXAMPLE_CHECK(tx_trace_disable());
            status = tx_trace_enable(g_trace_buffer, sizeof(g_trace_buffer), TRACEX_EX_OBJ_COUNT);
        }
        EXAMPLE_CHECK(status);

        for (UINT i = 0u; i < 4u; ++i)
        {
            example_platform_irq_trigger();
            EXAMPLE_CHECK(tx_semaphore_get(&g_handled_sem, example_ms_to_ticks(500u)));
        }

        EXAMPLE_CHECK(tx_trace_disable());

        ULONG isr_enter =
            tracex_example_count_event(g_trace_buffer, sizeof(g_trace_buffer), TX_TRACE_ISR_ENTER);
        ULONG isr_exit =
            tracex_example_count_event(g_trace_buffer, sizeof(g_trace_buffer), TX_TRACE_ISR_EXIT);
        ULONG user_marks =
            tracex_example_count_event(g_trace_buffer, sizeof(g_trace_buffer), USER_EVT_ISR_WAKE);

        EXAMPLE_ASSERT((g_isr_seq - seq_before) == 4u);
        /* 官方 ISR 记录的 Info 2 是中断号。节拍及其他中断不能补足软中断计数。 */
        const ULONG ids[] = {HW_SWI_TRACE_ID, APP_SWI_TRACE_ID};
        for (UINT i = 0u; i < EXAMPLE_ARRAY_SIZE(ids); ++i)
        {
            EXAMPLE_ASSERT(tracex_example_count_field(g_trace_buffer, sizeof(g_trace_buffer),
                                                      TX_TRACE_ISR_ENTER, 2u, ids[i]) == 4u);
            EXAMPLE_ASSERT(tracex_example_count_field(g_trace_buffer, sizeof(g_trace_buffer),
                                                      TX_TRACE_ISR_EXIT, 2u, ids[i]) == 4u);
        }
        EXAMPLE_ASSERT(user_marks == 4u);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG,
                         "round=%lu swi=4 isr_enter=%lu isr_exit=%lu marks=%lu last_wake=%lu us "
                         "irq14=4 app140=4",
                         round, isr_enter, isr_exit, user_marks, g_last_wake_us);
        tracex_example_log_summary(TAG, g_trace_buffer, sizeof(g_trace_buffer));

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1200u)));
    }
}

/** @brief 创建信号量、注册硬件 PFIC 软中断并创建中断处理与控制线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    EXAMPLE_CHECK(tx_semaphore_create(&g_isr_sem, "isr_sem", 0u));
    EXAMPLE_CHECK(tx_semaphore_create(&g_handled_sem, "hdl_sem", 0u));
    EXAMPLE_CHECK(example_platform_irq_register(trace_swi_handler));

    EXAMPLE_CHECK(tx_thread_create(&g_handler_thread, "isr_hdlr", handler_thread_entry, 0u,
                                   g_handler_stack, sizeof(g_handler_stack), TRACEX_PRIO_HIGH,
                                   TRACEX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START));
    return tx_thread_create(&g_ctrl_thread, "trx_ctrl", ctrl_thread_entry, 0u, g_ctrl_stack,
                            sizeof(g_ctrl_stack), TRACEX_PRIO_MEDIUM, TRACEX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
