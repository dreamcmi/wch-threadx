/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 中断设置事件标志示例：硬件软中断按中断源位图调用 tx_event_flags_set()。
 */
#include "tx_example_common.h"

#define TAG "TX_ISR_EVT"

#define IRQ_BIT_RX_DONE (1UL << 0)
#define IRQ_BIT_TX_EMPTY (1UL << 1)
#define IRQ_BIT_DMA_HALF (1UL << 2)
#define IRQ_BIT_ALL (IRQ_BIT_RX_DONE | IRQ_BIT_TX_EMPTY | IRQ_BIT_DMA_HALF)

static TX_THREAD g_handler_thread;
static TX_THREAD g_trigger_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_handler_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_trigger_stack[TX_EX_STACK_SMALL];
static TX_EVENT_FLAGS_GROUP g_hw_events;

/* 模拟外设中断状态寄存器，由触发线程写入后触发软中断。 */
static volatile ULONG g_pending_irq_bits = 0u;
static volatile ULONG g_isr_fires = 0u;

/** @brief 真实硬件 PFIC 软中断回调：读取模拟硬件状态位并按位或通知事件标志组。 */
static void event_swi_handler(void)
{
    ULONG bits = g_pending_irq_bits;
    g_pending_irq_bits = 0u;
    ++g_isr_fires;

    if (bits != 0u)
    {
        /* ISR 中使用 TX_OR 置位对应事件位，不覆盖尚未被线程消费的其他位。 */
        (void)tx_event_flags_set(&g_hw_events, bits, TX_OR);
    }
}

/** @brief 高优先级事件分发线程：等待任意中断事件位并逐位清除处理。
 *  @param thread_input 线程参数（未使用）。
 */
static void handler_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG rx_cnt = 0u;
    ULONG tx_cnt = 0u;
    ULONG dma_cnt = 0u;
    ULONG total = 0u;

    EXAMPLE_LOG_INFO(TAG, "ISR event flags dispatcher ready");
    for (;;)
    {
        ULONG actual = 0u;
        EXAMPLE_CHECK(
            tx_event_flags_get(&g_hw_events, IRQ_BIT_ALL, TX_OR_CLEAR, &actual, TX_WAIT_FOREVER));

        if ((actual & IRQ_BIT_RX_DONE) != 0u)
        {
            ++rx_cnt;
        }
        if ((actual & IRQ_BIT_TX_EMPTY) != 0u)
        {
            ++tx_cnt;
        }
        if ((actual & IRQ_BIT_DMA_HALF) != 0u)
        {
            ++dma_cnt;
        }

        ++total;
        example_platform_heartbeat(total);
        EXAMPLE_LOG_INFO(TAG, "events=0x%02lX rx=%lu tx=%lu dma=%lu isr=%lu", actual, rx_cnt,
                         tx_cnt, dma_cnt, g_isr_fires);
    }
}

/** @brief 模拟多种外设中断源轮流或组合到达，每 200 ms 触发一次硬件软中断。
 *  @param thread_input 线程参数（未使用）。
 */
static void trigger_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    static const ULONG k_patterns[] = {
        IRQ_BIT_RX_DONE,
        IRQ_BIT_TX_EMPTY,
        IRQ_BIT_DMA_HALF,
        IRQ_BIT_RX_DONE | IRQ_BIT_DMA_HALF,
    };
    ULONG idx = 0u;

    for (;;)
    {
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(200u)));
        g_pending_irq_bits = k_patterns[idx];
        idx = (idx + 1u) % EXAMPLE_ARRAY_SIZE(k_patterns);
        example_platform_irq_trigger();
    }
}

/** @brief 创建事件标志组、注册软中断并创建分发与触发线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    EXAMPLE_CHECK(tx_event_flags_create(&g_hw_events, "isr_flags"));
    EXAMPLE_CHECK(example_platform_irq_register(event_swi_handler));

    EXAMPLE_CHECK(tx_thread_create(&g_handler_thread, "evt_hdlr", handler_thread_entry, 0u,
                                   g_handler_stack, sizeof(g_handler_stack), TX_EX_PRIO_HIGH,
                                   TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START));
    return tx_thread_create(&g_trigger_thread, "trigger", trigger_thread_entry, 0u, g_trigger_stack,
                            sizeof(g_trigger_stack), TX_EX_PRIO_LOW, TX_EX_PRIO_LOW,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
