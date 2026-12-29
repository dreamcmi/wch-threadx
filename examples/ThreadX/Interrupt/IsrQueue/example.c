/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 中断发送消息到队列示例：硬件软中断使用 TX_NO_WAIT 投递结构化消息。
 */
#include "tx_example_common.h"

#define TAG "TX_ISR_Q"

typedef struct
{
    ULONG seq;
    ULONG payload;
} isr_packet_t;

static TX_THREAD g_consumer_thread;
static TX_THREAD g_trigger_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_consumer_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_trigger_stack[TX_EX_STACK_SMALL];
static TX_QUEUE g_isr_queue;
static ULONG g_isr_queue_buf[8 * 2];

static volatile ULONG g_isr_seq = 0u;
static volatile ULONG g_isr_sent = 0u;
static volatile ULONG g_isr_full_drops = 0u;

/** @brief 真实硬件 PFIC 软中断回调：构造 2-ULONG 消息并以 TX_NO_WAIT 写入队列。 */
static void queue_swi_handler(void)
{
    isr_packet_t pkt;
    ++g_isr_seq;
    pkt.seq = g_isr_seq;
    pkt.payload = 0xA000UL + (g_isr_seq & 0x0FFFUL);

    /* ISR 中严禁使用非零超时；队列满时统计丢弃数并立即返回。 */
    UINT status = tx_queue_send(&g_isr_queue, &pkt, TX_NO_WAIT);
    if (status == TX_SUCCESS)
    {
        ++g_isr_sent;
    }
    else if (status == TX_QUEUE_FULL)
    {
        ++g_isr_full_drops;
    }
}

/** @brief 消费者线程：按 FIFO 顺序接收 ISR 投递的消息并校验序号连续性。
 *  @param thread_input 线程参数（未使用）。
 */
static void consumer_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG expected_seq = 1u;
    ULONG received = 0u;

    EXAMPLE_LOG_INFO(TAG, "ISR queue consumer ready");
    for (;;)
    {
        isr_packet_t pkt;
        EXAMPLE_CHECK(tx_queue_receive(&g_isr_queue, &pkt, TX_WAIT_FOREVER));

        /* 若未发生队列满丢弃，则序号应严格连续递增。 */
        if (g_isr_full_drops == 0u)
        {
            EXAMPLE_ASSERT(pkt.seq == expected_seq);
        }
        expected_seq = pkt.seq + 1u;
        ++received;

        ULONG enqueued = 0u;
        EXAMPLE_CHECK(tx_queue_info_get(&g_isr_queue, TX_NULL, &enqueued, TX_NULL, TX_NULL, TX_NULL,
                                        TX_NULL));

        example_platform_heartbeat(received);
        EXAMPLE_LOG_INFO(TAG, "recv=%lu seq=%lu payload=0x%04lX enq=%lu isr_sent=%lu drop=%lu",
                         received, pkt.seq, pkt.payload, enqueued, g_isr_sent, g_isr_full_drops);
    }
}

/** @brief 触发线程：每 300 ms 连续触发两次软中断，模拟突发数据包到达。
 *  @param thread_input 线程参数（未使用）。
 */
static void trigger_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    for (;;)
    {
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(300u)));
        example_platform_irq_trigger();
        example_platform_irq_trigger();
    }
}

/** @brief 创建 2-ULONG 队列、注册 PFIC 软中断并创建消费与触发线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    EXAMPLE_CHECK(tx_queue_create(&g_isr_queue, "isr_q", TX_2_ULONG, g_isr_queue_buf,
                                  sizeof(g_isr_queue_buf)));
    EXAMPLE_CHECK(example_platform_irq_register(queue_swi_handler));

    EXAMPLE_CHECK(tx_thread_create(&g_consumer_thread, "q_cons", consumer_thread_entry, 0u,
                                   g_consumer_stack, sizeof(g_consumer_stack), TX_EX_PRIO_MEDIUM,
                                   TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START));
    return tx_thread_create(&g_trigger_thread, "trigger", trigger_thread_entry, 0u, g_trigger_stack,
                            sizeof(g_trigger_stack), TX_EX_PRIO_HIGH, TX_EX_PRIO_HIGH,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
