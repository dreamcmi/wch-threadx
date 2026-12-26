/**
 * SPDX-License-Identifier: Apache-2.0
 * @file user_mode.c
 * @brief H4 M/U 混合态示例：U 态线程每秒经队列上报计数，M 态线程取出并打印。
 */
#include "../example.h"
#include "platform.h"
#include "wch_user.h"

static TX_QUEUE messages;
static ULONG storage[4];
static TX_THREAD producer, consumer;
static _Alignas(16) UCHAR producer_stack[2048], consumer_stack[2048];
static WCH_USER_DATA UCHAR user_stack[2048];

/** @brief 用户线程只持有队列发送句柄，不直接接触内核对象或外设。 */
enum
{
    SEND_COUNT
};

static const wch_user_grant grants[] = {
    [SEND_COUNT] = {WCH_U_QUEUE_SEND, &messages},
};

/** @brief U 态计数线程：每秒休眠一次并经由 ECALL 向 M 态队列发送计数。 */
static WCH_USER_CODE void count_samples(ULONG count)
{
    for (;;)
    {
        if (wch_u_sleep(TX_TIMER_TICKS_PER_SECOND) != TX_SUCCESS)
            return;
        ++count;
        if (wch_u_queue_send(SEND_COUNT, &count, TX_WAIT_FOREVER) != TX_SUCCESS)
            return;
    }
}

/** @brief M 态打印线程：取出 U 线程上报的计数并从串口输出。 */
static void print_count(ULONG input)
{
    (void)input;
    ULONG count;
    for (;;)
    {
        example_check(tx_queue_receive(&messages, &count, TX_WAIT_FOREVER));
        wch_log("count", count);
    }
}

static const wch_user_config counter = {
    count_samples, 0, user_stack, sizeof(user_stack), grants, sizeof(grants) / sizeof(grants[0]),
};

/** @brief 内核初始化后调用，创建队列、U 态计数线程与 M 态打印线程。
 *  @param first_unused_memory 内核空闲区首地址，本示例使用静态内存。
 */
void tx_application_define(void *first_unused_memory)
{
    (void)first_unused_memory;
    example_init();
    example_check(tx_queue_create(&messages, "messages", TX_1_ULONG, storage, sizeof(storage)));
    example_check(wch_user_thread_create(&producer, "counter", &counter, producer_stack,
                                         sizeof(producer_stack), 10, 10, TX_NO_TIME_SLICE,
                                         TX_AUTO_START));
    example_check(tx_thread_create(&consumer, "printer", print_count, 0, consumer_stack,
                                   sizeof(consumer_stack), 5, 5, TX_NO_TIME_SLICE, TX_AUTO_START));
}
