/**
 * SPDX-License-Identifier: Apache-2.0
 * @file queue.c
 * @brief 单核双线程消息队列示例：发送线程每 100 ms 入队，高优先级接收线程取出并更新计数。
 */
#include "../example.h"

static TX_QUEUE queue;
static ULONG queue_buf[4];
static TX_THREAD sender, receiver;
static _Alignas(16) UCHAR sender_stack[TX_MINIMUM_STACK];
static _Alignas(16) UCHAR receiver_stack[TX_MINIMUM_STACK];

/** @brief 在调试器中观察此变量，正常运行时每 100 ms 加 1（每秒增加 10）。 */
volatile ULONG example_count;

/** @brief 每 100 ms 递增局部序号并写入队列。 */
static void sender_entry(ULONG input)
{
    ULONG value = input;
    for (;;)
    {
        example_check(tx_thread_sleep(100));
        ++value;
        example_check(tx_queue_send(&queue, &value, TX_WAIT_FOREVER));
    }
}

/** @brief 优先级高于发送线程，收到消息后立即取出更新计数。 */
static void receiver_entry(ULONG input)
{
    (void)input;
    ULONG value;
    for (;;)
    {
        example_check(tx_queue_receive(&queue, &value, TX_WAIT_FOREVER));
        example_count = value;
    }
}

/** @brief 内核初始化后调用，创建消息队列与收发两个线程。
 *  @param first_unused_memory 内核空闲区首地址，本示例使用静态内存。
 */
void tx_application_define(void *first_unused_memory)
{
    (void)first_unused_memory;
    example_init();
    example_check(tx_queue_create(&queue, "queue", TX_1_ULONG, queue_buf, sizeof(queue_buf)));
    example_check(tx_thread_create(&receiver, "receiver", receiver_entry, 0, receiver_stack,
                                   sizeof(receiver_stack), 3, 3, TX_NO_TIME_SLICE, TX_AUTO_START));
    example_check(tx_thread_create(&sender, "sender", sender_entry, 0, sender_stack,
                                   sizeof(sender_stack), 4, 4, TX_NO_TIME_SLICE, TX_AUTO_START));
}
