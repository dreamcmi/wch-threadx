/**
 * SPDX-License-Identifier: Apache-2.0
 * @file user_mode.c
 * @brief 单核 M/U 混合态示例：U 态线程定时休眠并通过队列向 M 态线程上报计数。
 */
#include "../example.h"
#include "wch_user.h"

static TX_QUEUE queue;
static ULONG queue_buf[4];
static TX_THREAD sender, receiver;
static _Alignas(16) UCHAR sender_stack[2048];
static _Alignas(16) UCHAR receiver_stack[TX_MINIMUM_STACK];
static WCH_USER_DATA UCHAR user_stack[512];

/** @brief 在调试器中观察此变量，正常运行时每 100 ms 加 1（每秒增加 10）。 */
volatile ULONG example_count;

/** @brief 用户线程只持有队列发送句柄，不直接接触内核对象地址。 */
enum
{
    SEND_VALUE
};

static const wch_user_grant grants[] = {
    [SEND_VALUE] = {WCH_U_QUEUE_SEND, &queue},
};

/** @brief U 态发送线程：每 100 ms 经由 ECALL 向 M 态队列发送递增计数。 */
static WCH_USER_CODE void sender_entry(ULONG value)
{
    for (;;)
    {
        if (wch_u_sleep(100) != TX_SUCCESS)
            return;
        ++value;
        if (wch_u_queue_send(SEND_VALUE, &value, TX_WAIT_FOREVER) != TX_SUCCESS)
            return;
    }
}

/** @brief M 态接收线程：取出队列消息并更新到 M 区观察变量。 */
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

static const wch_user_config sender_config = {
    sender_entry, 0, user_stack, sizeof(user_stack), grants, sizeof(grants) / sizeof(grants[0]),
};

/** @brief 内核初始化后调用，创建消息队列、M 态接收线程与 U 态发送线程。
 *  @param first_unused_memory 内核空闲区首地址，本示例使用静态内存。
 */
void tx_application_define(void *first_unused_memory)
{
    (void)first_unused_memory;
    example_init();
    example_check(tx_queue_create(&queue, "queue", TX_1_ULONG, queue_buf, sizeof(queue_buf)));
    example_check(tx_thread_create(&receiver, "receiver", receiver_entry, 0, receiver_stack,
                                   sizeof(receiver_stack), 3, 3, TX_NO_TIME_SLICE, TX_AUTO_START));
    example_check(wch_user_thread_create(&sender, "sender", &sender_config, sender_stack,
                                         sizeof(sender_stack), 4, 4, TX_NO_TIME_SLICE,
                                         TX_AUTO_START));
}
