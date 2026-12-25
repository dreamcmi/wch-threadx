/**
 * SPDX-License-Identifier: Apache-2.0
 * @file user_app.c
 * @brief 单核 M/U 混合态示例：U 态线程等待信号量并通过队列向 M 态接收线程上报计数。
 */
#include "tx_api.h"
#include "platform.h"
#include "wch_user.h"

#if WCH_RAM_KB <= 12
#define USER_STACK_BYTES 512u
#elif WCH_RAM_KB <= 32
#define USER_STACK_BYTES 1024u
#else
#define USER_STACK_BYTES 2048u
#endif

static TX_TIMER timer;
static TX_SEMAPHORE ready;
static TX_QUEUE queue;
static ULONG storage[4];
static TX_THREAD sender, receiver;
static _Alignas(16) UCHAR sender_stack[2048];
static _Alignas(16) UCHAR receiver_stack[TX_MINIMUM_STACK];
static WCH_USER_DATA UCHAR user_stack[USER_STACK_BYTES];

/** @brief 在调试器观察此值，正常运行时每秒增加 10。 */
volatile ULONG example_count;

/** @brief 用户线程只持有两项静态授权句柄，无法直接接触内核对象地址。 */
enum
{
    WAIT_READY,
    SEND_VALUE
};

static const wch_user_grant grants[] = {
    [WAIT_READY] = {WCH_U_SEMAPHORE_GET, &ready},
    [SEND_VALUE] = {WCH_U_QUEUE_SEND, &queue},
};

/** @brief M 态接收线程从队列取出 U 线程上报的计数并更新到 M 区观察变量。 */
static void receive(ULONG input)
{
    (void)input;
    ULONG value;
    for (;;)
    {
        if (tx_queue_receive(&queue, &value, TX_WAIT_FOREVER) != TX_SUCCESS)
            wch_panic(0x21);
        example_count = value;
    }
}

/** @brief M 态定时器回调，每 100 ms 释放一次信号量唤醒 U 态发送线程。 */
static void notify(ULONG input)
{
    (void)input;
    if (tx_semaphore_put(&ready) != TX_SUCCESS)
        wch_panic(0x22);
}

/** @brief U 态发送线程：阻塞等信号，将局部递增序号经由 ECALL 发送给 M 态队列。 */
static WCH_USER_CODE void send_value(ULONG value)
{
    while (wch_u_semaphore_get(WAIT_READY, TX_WAIT_FOREVER) == TX_SUCCESS)
    {
        ++value;
        if (wch_u_queue_send(SEND_VALUE, &value, TX_WAIT_FOREVER) != TX_SUCCESS)
            return;
    }
}

static const wch_user_config sender_config = {
    send_value, 0, user_stack, sizeof(user_stack), grants, sizeof(grants) / sizeof(grants[0]),
};

/** @brief 调度开始前在 M 态创建通信对象、M 接收线程与 U 发送线程。 */
void tx_application_define(void *first_unused_memory)
{
    (void)first_unused_memory;
    if (tx_semaphore_create(&ready, "ready", 0) != TX_SUCCESS)
        wch_panic(0x25);
    if (tx_queue_create(&queue, "queue", TX_1_ULONG, storage, sizeof(storage)) != TX_SUCCESS ||
        tx_thread_create(&receiver, "receiver", receive, 0, receiver_stack, sizeof(receiver_stack),
                         3, 3, TX_NO_TIME_SLICE, TX_AUTO_START) != TX_SUCCESS)
        wch_panic(0x26);
    if (wch_user_thread_create(&sender, "sender", &sender_config, sender_stack,
                               sizeof(sender_stack), 4, 4, TX_NO_TIME_SLICE,
                               TX_AUTO_START) != TX_SUCCESS ||
        tx_timer_create(&timer, "pulse", notify, 0, 100, 100, TX_AUTO_ACTIVATE) != TX_SUCCESS)
        wch_panic(0x27);
}
