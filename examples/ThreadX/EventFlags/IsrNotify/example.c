/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 真实硬件软中断（PFIC SWI IRQ 14）唤醒事件标志示例：ISR 中仅调用 ISR 安全 API。
 */
#include "tx_example_common.h"

#define TAG "TX_EF_ISR"

#define EVT_SWI_FIRED (1UL << 0)

static TX_EVENT_FLAGS_GROUP g_isr_events;

static TX_THREAD g_handler_thread;
static TX_THREAD g_trigger_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_handler_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_trigger_stack[TX_EX_STACK_SMALL];

/* 中断与线程共享状态：仅在 ISR 写入或在线程中读取。 */
static volatile ULONG g_isr_count = 0u;
static volatile UINT g_isr_last_status = TX_SUCCESS;
static volatile ULONG g_trigger_cycle = 0u;

/** @brief 平台软件中断（PFIC SWI IRQ 14）真实硬件中断服务回调。
 *  @details 本函数经 WCH_THREADX_IRQ 统一汇编入口调用，处于真实硬件中断上下文：
 *           严禁阻塞、严禁输出耗时串口日志，仅允许调用 ISR 安全的 tx_event_flags_set(..., TX_OR)。
 */
static void swi_isr_callback(void)
{
    g_isr_count++;
    /* 仅执行置位操作（TX_OR），把耗时处理延迟到高优先级线程上下文中完成（ISR 顶半部/底半部模型）。
     */
    g_isr_last_status = tx_event_flags_set(&g_isr_events, EVT_SWI_FIRED, TX_OR);
}

/** @brief 中断底半部处理线程（高优先级）：被真实 SWI ISR 立即唤醒并统计唤醒延迟。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void handler_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG handled = 0u;

    EXAMPLE_LOG_INFO(TAG, "ISR bottom-half thread ready (PFIC SWI IRQ 14)");
    for (;;)
    {
        ULONG actual = 0u;

        /* 阻塞等待真实硬件软中断置位 EVT_SWI_FIRED，并原子清除标志位。 */
        EXAMPLE_CHECK(tx_event_flags_get(&g_isr_events, EVT_SWI_FIRED, TX_OR_CLEAR, &actual,
                                         TX_WAIT_FOREVER));
        ULONG wake_cycle = example_platform_cycle_get();

        EXAMPLE_CHECK(g_isr_last_status);
        EXAMPLE_ASSERT((actual & EVT_SWI_FIRED) != 0u);

        ++handled;
        ULONG latency_us = example_cycles_to_us(g_trigger_cycle, wake_cycle);
        example_platform_heartbeat(handled);
        EXAMPLE_LOG_INFO(TAG, "SWI handled=%lu isr_cnt=%lu wakeup_latency=%lu us", handled,
                         g_isr_count, latency_us);
    }
}

/** @brief 中断触发线程（低优先级）：周期触发真实硬件 PFIC 软中断，模拟外设中断事件。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void trigger_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(350u)));

        /* 记录触发前的高精度周期计数，随后写入 PFIC->IPSR 触发真实的 IRQ 14 硬件中断。 */
        g_trigger_cycle = example_platform_cycle_get();
        example_platform_irq_trigger();
    }
}

/** @brief 创建事件标志组、注册硬件软中断回调并创建底半部与触发线程。
 *  @return TX_SUCCESS 表示初始化成功；若平台未启用 WCH_EXAMPLE_SWI 将返回 TX_FEATURE_NOT_ENABLED。
 */
UINT example_init(void)
{
    UINT status = tx_event_flags_create(&g_isr_events, "isr_ef");
    if (status != TX_SUCCESS)
    {
        return status;
    }

    /* 注册并使能平台软件中断（由 cmake/examples.cmake 自动开启 WCH_EXAMPLE_SWI 向量绑定）。 */
    status = example_platform_irq_register(swi_isr_callback);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    /* 先创建高优先级底半部线程，确保首次触发中断前该线程已处于等待态。 */
    status = tx_thread_create(&g_handler_thread, "ef_isr_hdl", handler_thread_entry, 0u,
                              g_handler_stack, sizeof(g_handler_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_trigger_thread, "ef_isr_trig", trigger_thread_entry, 0u,
                            g_trigger_stack, sizeof(g_trigger_stack), TX_EX_PRIO_LOW,
                            TX_EX_PRIO_LOW, TX_NO_TIME_SLICE, TX_AUTO_START);
}
