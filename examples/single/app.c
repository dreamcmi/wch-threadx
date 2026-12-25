/**
 * SPDX-License-Identifier: Apache-2.0
 * @file app.c
 * @brief 定时器每 100 ms 发一次信号。普通配置下，发送线程把序号交给更高优先级的接收线程。
 */
#include "tx_api.h"
#include "platform.h"

static TX_TIMER timer;
static TX_SEMAPHORE ready;
static TX_THREAD sender;
static _Alignas(16) UCHAR sender_stack[TX_MINIMUM_STACK];
/** @brief 在调试器观察此值，正常运行时每秒增加 10。 */
volatile ULONG example_count;

/** @brief 核对 ThreadX 返回值，出错时保留真实 status 与精确调用点地址后停机。 */
static inline __attribute__((always_inline)) void check(UINT status)
{
    if (status != TX_SUCCESS)
        wch_panic_detail(WCH_FAULT_APP_API, status);
}

#if WCH_RAM_KB > 2
static TX_QUEUE queue;
static ULONG storage[4];
static TX_THREAD receiver;
static _Alignas(16) UCHAR receiver_stack[TX_MINIMUM_STACK];

/** @brief 接收线程只在有新数据时运行，更新完计数后继续等待。 */
static void receive(ULONG input)
{
    (void)input;
    ULONG value;
    for (;;)
    {
        check(tx_queue_receive(&queue, &value, TX_WAIT_FOREVER));
        example_count = value;
    }
}
#endif

/** @brief 定时器回调不等待。2 至 8 KiB 配置直接在中断中执行此函数。 */
static void notify(ULONG input)
{
    (void)input;
    check(tx_semaphore_put(&ready));
}

/** @brief 2 KiB 芯片直接更新序号，其余型号通过队列交给接收线程。 */
static void send_value(ULONG input)
{
    ULONG value = input;
    for (;;)
    {
        check(tx_semaphore_get(&ready, TX_WAIT_FOREVER));
        ++value;
#if WCH_RAM_KB > 2
        check(tx_queue_send(&queue, &value, TX_WAIT_FOREVER));
#else
        example_count = value;
#endif
    }
}

/** @brief 在调度开始前创建静态对象，不依赖堆和板上外设。
 *  @param first_unused_memory 内核给出的空闲区首地址，本示例不使用。
 */
void tx_application_define(void *first_unused_memory)
{
    (void)first_unused_memory;
    check(tx_semaphore_create(&ready, "ready", 0));
#if WCH_RAM_KB > 2
    check(tx_queue_create(&queue, "queue", TX_1_ULONG, storage, sizeof(storage)));
    check(tx_thread_create(&receiver, "receiver", receive, 0, receiver_stack,
                           sizeof(receiver_stack), 3, 3, TX_NO_TIME_SLICE, TX_AUTO_START));
#endif
    check(tx_thread_create(&sender, "sender", send_value, 0, sender_stack, sizeof(sender_stack), 4,
                           4, TX_NO_TIME_SLICE, TX_AUTO_START));
    check(tx_timer_create(&timer, "pulse", notify, 0, 100, 100, TX_AUTO_ACTIVATE));
}
