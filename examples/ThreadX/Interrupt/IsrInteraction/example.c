/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 中断与线程综合交互示例：真实硬件 PFIC 软中断采样入队并触发告警事件。
 */
#include "tx_example_common.h"

#define TAG "TX_ISR_INT"

#define EVT_SAMPLE_READY (1UL << 0)
#define EVT_ALERT_HIGH (1UL << 1)
#define ALERT_THRESHOLD 800u
#define WINDOW_SIZE 4u

typedef struct
{
    ULONG seq;
    ULONG sample;
} isr_sample_msg_t;

static TX_THREAD g_trigger_thread;
static TX_THREAD g_consumer_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_trigger_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_consumer_stack[TX_EX_STACK_SMALL];
static TX_QUEUE g_sample_queue;
static ULONG g_sample_storage[8 * 2];
static TX_EVENT_FLAGS_GROUP g_isr_events;

/* 模拟外设采样寄存器与中断统计计数。 */
static volatile ULONG g_hw_reg_seq = 0u;
static volatile ULONG g_hw_reg_sample = 0u;
static volatile ULONG g_isr_count = 0u;
static volatile ULONG g_isr_dropped = 0u;

/** @brief 真实硬件 PFIC 软中断回调（经 WCH_THREADX_IRQ 汇编入口调度）。
 *  @details ISR 内仅读取模拟寄存器、以 TX_NO_WAIT 入队并置位事件标志，严禁阻塞或输出日志。
 */
static void sensor_swi_handler(void)
{
    isr_sample_msg_t msg;
    msg.seq = g_hw_reg_seq;
    msg.sample = g_hw_reg_sample;
    ++g_isr_count;

    if (tx_queue_send(&g_sample_queue, &msg, TX_NO_WAIT) != TX_SUCCESS)
    {
        ++g_isr_dropped;
    }

    ULONG flags = EVT_SAMPLE_READY;
    if (msg.sample >= ALERT_THRESHOLD)
    {
        flags |= EVT_ALERT_HIGH;
    }
    (void)tx_event_flags_set(&g_isr_events, flags, TX_OR);
}

/** @brief 低优先级触发线程：周期写入模拟采样值并触发硬件 PFIC 软中断。
 *  @param thread_input 线程参数（未使用）。
 */
static void trigger_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG seq = 0u;

    for (;;)
    {
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(150u)));
        ++seq;
        g_hw_reg_seq = seq;
        /* 每 4 拍生成一个越限样本（900 >= 800），其余为常规样本。 */
        g_hw_reg_sample = (seq % 4u == 0u) ? 900u : (400u + (seq % 4u) * 100u);
        example_platform_irq_trigger();
    }
}

/** @brief 高优先级消费线程：响应 ISR 通知，排空样本队列并统计告警次数。
 *  @param thread_input 线程参数（未使用）。
 */
static void consumer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG processed = 0u;
    ULONG alerts = 0u;
    ULONG window[WINDOW_SIZE] = {0u};
    UINT next = 0u;
    UINT used = 0u;
    ULONG sum = 0u;

    EXAMPLE_LOG_INFO(TAG, "ISR interaction consumer ready");
    for (;;)
    {
        ULONG actual_flags = 0u;
        EXAMPLE_CHECK(tx_event_flags_get(&g_isr_events, EVT_SAMPLE_READY | EVT_ALERT_HIGH,
                                         TX_OR_CLEAR, &actual_flags, TX_WAIT_FOREVER));

        if ((actual_flags & EVT_ALERT_HIGH) != 0u)
        {
            ++alerts;
        }

        isr_sample_msg_t msg;
        while (tx_queue_receive(&g_sample_queue, &msg, TX_NO_WAIT) == TX_SUCCESS)
        {
            ++processed;
            /* 仅累加最近四个到达的样本。窗口大小独立于会回绕的累计计数。 */
            sum -= window[next];
            window[next] = msg.sample;
            sum += msg.sample;
            next = (next + 1u) % WINDOW_SIZE;
            if (used < WINDOW_SIZE)
            {
                ++used;
            }
            if (used == WINDOW_SIZE && g_isr_dropped == 0u)
            {
                EXAMPLE_ASSERT(sum == 500u + 600u + 700u + 900u);
            }
            example_platform_heartbeat(processed);
            EXAMPLE_LOG_INFO(TAG, "seq=%lu sample=%lu avg=%lu alerts=%lu isr=%lu drop=%lu", msg.seq,
                             msg.sample, sum / used, alerts, g_isr_count, g_isr_dropped);
        }
    }
}

/** @brief 创建队列、事件标志组，注册 PFIC 软中断并创建消费与触发线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    EXAMPLE_CHECK(tx_queue_create(&g_sample_queue, "isr_samples", TX_2_ULONG, g_sample_storage,
                                  sizeof(g_sample_storage)));
    EXAMPLE_CHECK(tx_event_flags_create(&g_isr_events, "isr_evts"));
    EXAMPLE_CHECK(example_platform_irq_register(sensor_swi_handler));

    EXAMPLE_CHECK(tx_thread_create(&g_consumer_thread, "consumer", consumer_thread_entry, 0u,
                                   g_consumer_stack, sizeof(g_consumer_stack), TX_EX_PRIO_HIGH,
                                   TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START));
    return tx_thread_create(&g_trigger_thread, "trigger", trigger_thread_entry, 0u, g_trigger_stack,
                            sizeof(g_trigger_stack), TX_EX_PRIO_LOW, TX_EX_PRIO_LOW,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
