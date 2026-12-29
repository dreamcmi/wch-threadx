/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 中断释放信号量示例：硬件软中断调用 tx_semaphore_put() 立即唤醒高优先级线程。
 */
#include "tx_example_common.h"

#define TAG "TX_ISR_SEM"

static TX_THREAD g_handler_thread;
static TX_THREAD g_trigger_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_handler_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_trigger_stack[TX_EX_STACK_SMALL];
static TX_SEMAPHORE g_isr_sem;

static volatile ULONG g_isr_count = 0u;
static volatile ULONG g_isr_cycle = 0u;

/** @brief 真实硬件 PFIC 软中断回调：记录高精度时间戳并释放信号量唤醒处理线程。 */
static void sem_swi_handler(void)
{
    g_isr_cycle = example_platform_cycle_get();
    ++g_isr_count;
    /* tx_semaphore_put() 允许在 ISR 调用且永不阻塞；退出 ISR 时立即切往高优先级线程。 */
    (void)tx_semaphore_put(&g_isr_sem);
}

/** @brief 高优先级中断后半部线程：等待 ISR 信号量并统计唤醒延迟。
 *  @param thread_input 线程参数（未使用）。
 */
static void handler_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG handled = 0u;

    EXAMPLE_LOG_INFO(TAG, "high-priority ISR semaphore handler ready");
    for (;;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_isr_sem, TX_WAIT_FOREVER));
        ULONG wake_cycle = example_platform_cycle_get();
        ULONG latency_cycles = (ULONG)(wake_cycle - g_isr_cycle);
        ULONG latency_us = example_cycles_to_us(g_isr_cycle, wake_cycle);

        ++handled;
        example_platform_heartbeat(handled);
        EXAMPLE_LOG_INFO(TAG, "handled=%lu isr=%lu wake_latency=%lu cycles (%lu us)", handled,
                         g_isr_count, latency_cycles, latency_us);
    }
}

/** @brief 低优先级触发线程：每 250 ms 触发一次硬件 PFIC 软中断。
 *  @param thread_input 线程参数（未使用）。
 */
static void trigger_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    for (;;)
    {
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(250u)));
        example_platform_irq_trigger();
    }
}

/** @brief 创建信号量，注册 PFIC 软中断并创建高/低优先级线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    EXAMPLE_CHECK(tx_semaphore_create(&g_isr_sem, "isr_sem", 0u));
    EXAMPLE_CHECK(example_platform_irq_register(sem_swi_handler));

    EXAMPLE_CHECK(tx_thread_create(&g_handler_thread, "isr_hdlr", handler_thread_entry, 0u,
                                   g_handler_stack, sizeof(g_handler_stack), TX_EX_PRIO_HIGHEST,
                                   TX_EX_PRIO_HIGHEST, TX_NO_TIME_SLICE, TX_AUTO_START));
    return tx_thread_create(&g_trigger_thread, "trigger", trigger_thread_entry, 0u, g_trigger_stack,
                            sizeof(g_trigger_stack), TX_EX_PRIO_LOW, TX_EX_PRIO_LOW,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
