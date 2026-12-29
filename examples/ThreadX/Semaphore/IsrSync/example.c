/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 中断与线程同步示例：通过真实硬件 PFIC 软中断（IRQ 14）在 ISR 中调用
 *        tx_semaphore_put() 唤醒高优先级处理线程，并测量 ISR 到线程的唤醒延迟。
 */
#include "tx_example_common.h"

#define TAG "TX_SEM_ISR"

static TX_THREAD g_handler_thread;
static TX_THREAD g_trigger_thread;

static EXAMPLE_STACK_ALIGN UCHAR g_handler_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_trigger_stack[TX_EX_STACK_SMALL];

static TX_SEMAPHORE g_isr_sem;

static volatile ULONG g_isr_count = 0u;
static volatile ULONG g_isr_cycle = 0u;

/** @brief 平台软件中断回调（真实硬件 PFIC IRQ 14 上下文，由 WCH_THREADX_IRQ 统一入口调度）。
 *  @details ISR 规则：严禁调用任何可能阻塞的 API、互斥量操作或长串口日志输出；
 *           此处仅记录时间戳并调用 ISR 安全的 tx_semaphore_put() 通知处理线程。
 */
static void swi_isr_callback(void)
{
    g_isr_cycle = example_platform_cycle_get();
    g_isr_count++;
    /* tx_semaphore_put() 是 ISR 安全 API；中断退出时调度器将立即切往高优先级处理线程。 */
    (void)tx_semaphore_put(&g_isr_sem);
}

/** @brief 高优先级中断后半部处理线程：阻塞等待 ISR 释放信号量，测量唤醒延迟并打印日志。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void handler_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG handled = 0u;

    EXAMPLE_LOG_INFO(TAG, "ISR-to-thread semaphore sync demo started (PFIC SWI IRQ 14)");
    for (;;)
    {
        /* 无中断事件时挂起休眠，由真实硬件软中断唤醒。 */
        EXAMPLE_CHECK(tx_semaphore_get(&g_isr_sem, TX_WAIT_FOREVER));
        ULONG wake_cycle = example_platform_cycle_get();
        ULONG isr_cycle = g_isr_cycle;
        ULONG isr_total = g_isr_count;

        ++handled;
        ULONG latency_us = example_cycles_to_us(isr_cycle, wake_cycle);
        EXAMPLE_ASSERT(isr_total >= handled);

        example_platform_heartbeat(handled);
        EXAMPLE_LOG_INFO(TAG, "handled=%lu isr_total=%lu wake_latency=%luus tick=%lu", handled,
                         isr_total, latency_us, tx_time_get());
    }
}

/** @brief 触发线程：每 300 ms 触发一次硬件 PFIC 软中断，模拟外设硬件事件到达。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void trigger_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(300u)));
        /* 写 PFIC->IPSR 触发真实硬件 IRQ 14，进入 WCH_THREADX_IRQ -> swi_isr_callback()。 */
        example_platform_irq_trigger();
    }
}

/** @brief 先创建信号量并注册硬件软中断回调，再创建处理线程与触发线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    /* 必须先创建好 g_isr_sem，再注册并使能软中断，防止中断早于对象初始化触发。 */
    UINT status = tx_semaphore_create(&g_isr_sem, "isr_sem", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = example_platform_irq_register(swi_isr_callback);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_handler_thread, "isr_handler", handler_thread_entry, 0u,
                              g_handler_stack, sizeof(g_handler_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_trigger_thread, "irq_trigger", trigger_thread_entry, 0u,
                            g_trigger_stack, sizeof(g_trigger_stack), TX_EX_PRIO_MEDIUM,
                            TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
}
