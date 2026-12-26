/**
 * SPDX-License-Identifier: Apache-2.0
 * @file user_amp.c
 * @brief H4 双核 AMP + M/U 混合态示例：U 态线程定时上报计数，M 态线程推进握手并打印。
 */
#include "../example.h"
#include "platform.h"
#include "wch_user.h"

static TX_QUEUE messages;
static ULONG storage[4];
static TX_THREAD producer, consumer;
static _Alignas(16) UCHAR producer_stack[2048], consumer_stack[2048];
static WCH_USER_DATA UCHAR user_stack[2048];

/** @brief 用户线程只持有队列发送句柄，不直接接触内核对象、串口或 AMP 硬件。 */
enum
{
    SEND_COUNT
};

static const wch_user_grant grants[] = {
    [SEND_COUNT] = {WCH_U_QUEUE_SEND, &messages},
};

/** @brief U 态计数线程：每 10 ms 经由 ECALL 向 M 态队列发送递增序号。 */
static WCH_USER_CODE void count_samples(ULONG count)
{
    for (;;)
    {
        if (wch_u_sleep(TX_TIMER_TICKS_PER_SECOND / 100u) != TX_SUCCESS)
            return;
        ++count;
        if (wch_u_queue_send(SEND_COUNT, &count, TX_WAIT_FOREVER) != TX_SUCCESS)
            return;
    }
}

/** @brief M 态打印线程：每次收到消息推进一次核间握手，每满 1 秒打印秒数与对端进度。 */
static void print_count(ULONG input)
{
    (void)input;
    ULONG count;
    for (;;)
    {
        /* 用户线程退出或发生异常时，M 线程仍需推进握手，避免对端误报超时。 */
        UINT status = tx_queue_receive(&messages, &count, TX_TIMER_TICKS_PER_SECOND);
        if (status == TX_QUEUE_EMPTY)
        {
            (void)amp_poll();
            wch_log("counter stopped", wch_user_fault.cause);
            continue;
        }
        example_check(status);
        ULONG peer = amp_poll();
        if (count % 100u == 0)
        {
            wch_log("count", count / 100u);
            wch_log("peer", peer);
        }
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
