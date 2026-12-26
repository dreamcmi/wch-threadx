/**
 * SPDX-License-Identifier: Apache-2.0
 * @file queue.c
 * @brief H4 双线程消息队列示例：发送线程每秒入队，高优先级接收线程取出并打印。
 */
#include "../example.h"
#include "platform.h"

static TX_QUEUE messages;
static ULONG storage[4];
static TX_THREAD sender, receiver;
static _Alignas(16) UCHAR sender_stack[2048], receiver_stack[2048];

/** @brief 每秒递增计数并发送到队列。 */
static void sender_entry(ULONG input)
{
    ULONG count = input;
    for (;;)
    {
        example_check(tx_thread_sleep(TX_TIMER_TICKS_PER_SECOND));
        ++count;
        example_check(tx_queue_send(&messages, &count, TX_WAIT_FOREVER));
    }
}

/** @brief 优先级高于发送线程，收到消息后立即取出并打印。 */
static void receiver_entry(ULONG input)
{
    (void)input;
    ULONG count;
    for (;;)
    {
        example_check(tx_queue_receive(&messages, &count, TX_WAIT_FOREVER));
        wch_log("count", count);
    }
}

/** @brief 内核初始化后调用，创建消息队列与收发两个线程。
 *  @param first_unused_memory 内核空闲区首地址，本示例使用静态内存。
 */
void tx_application_define(void *first_unused_memory)
{
    (void)first_unused_memory;
    example_init();
    example_check(tx_queue_create(&messages, "messages", TX_1_ULONG, storage, sizeof(storage)));
    example_check(tx_thread_create(&sender, "sender", sender_entry, 0, sender_stack,
                                   sizeof(sender_stack), 10, 10, TX_NO_TIME_SLICE, TX_AUTO_START));
    example_check(tx_thread_create(&receiver, "receiver", receiver_entry, 0, receiver_stack,
                                   sizeof(receiver_stack), 5, 5, TX_NO_TIME_SLICE, TX_AUTO_START));
}
