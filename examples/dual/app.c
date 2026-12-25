/**
 * SPDX-License-Identifier: Apache-2.0
 * @file app.c
 * @brief 用软件定时器唤醒计数线程，再通过队列把结果交给打印线程。
 */
#include "tx_api.h"
#include "platform.h"
#ifdef WCH_USER_MODE
#include "wch_user.h"
#endif

#define SAMPLES_PER_SECOND 100u

static TX_TIMER timer;
static TX_SEMAPHORE pulse;
static TX_QUEUE messages;
static ULONG storage[4];
static TX_THREAD producer, consumer;
static _Alignas(16) UCHAR producer_stack[2048], consumer_stack[2048];

/** @brief 出错时保留真实 ThreadX 状态码与精确调用方地址后停核。 */
static inline __attribute__((always_inline)) void check(UINT status)
{
    if (status != TX_SUCCESS)
        wch_panic_detail(WCH_FAULT_APP_API, status);
}

/** @brief 每 10 毫秒触发一次。回调只发信号，耗时的工作交给线程。 */
static void on_timer(ULONG unused)
{
    (void)unused;
    check(tx_semaphore_put(&pulse));
}

#ifdef WCH_USER_MODE
/** @brief 用户线程只知道两个句柄。时钟、串口和 AMP 仍由 M 态管理。 */
enum
{
    WAIT_PULSE,
    SEND_COUNT
};
static const wch_user_grant grants[] = {
    [WAIT_PULSE] = {WCH_U_SEMAPHORE_GET, &pulse},
    [SEND_COUNT] = {WCH_U_QUEUE_SEND, &messages},
};
static WCH_USER_DATA UCHAR user_stack[2048];

/** @brief 用户态计数线程。阻塞等信号，再把本地变量通过队列交给 M 态线程。 */
static WCH_USER_CODE void count_samples(ULONG count)
{
    while (wch_u_semaphore_get(WAIT_PULSE, TX_WAIT_FOREVER) == TX_SUCCESS)
    {
        ++count;
        if (wch_u_queue_send(SEND_COUNT, &count, TX_WAIT_FOREVER) != TX_SUCCESS)
            return;
    }
}
static const wch_user_config counter = {
    count_samples, 0, user_stack, sizeof(user_stack), grants, sizeof(grants) / sizeof(grants[0])};
#else
/** @brief 默认的 M 态计数线程，直接调用 ThreadX。 */
static void count_samples(ULONG unused)
{
    (void)unused;
    ULONG count = 0;
    for (;;)
    {
        check(tx_semaphore_get(&pulse, TX_WAIT_FOREVER));
        ++count;
        check(tx_queue_send(&messages, &count, TX_WAIT_FOREVER));
    }
}
#endif

/** @brief 每次取到消息都处理核间通信，每满一秒才打印一次。 */
static void print_count(ULONG unused)
{
    (void)unused;
    ULONG count;
    for (;;)
    {
#ifdef WCH_USER_MODE
        /* 用户线程停止后，打印线程仍能报告原因并维持双核握手。 */
        UINT status = tx_queue_receive(&messages, &count, TX_TIMER_TICKS_PER_SECOND);
        if (status == TX_QUEUE_EMPTY)
        {
            wch_log("counter stopped", wch_user_fault.cause);
#ifdef WCH_AMP
            (void)amp_poll();
#endif
            continue;
        }
        check(status);
#else
        check(tx_queue_receive(&messages, &count, TX_WAIT_FOREVER));
#endif
#ifdef WCH_AMP
        ULONG peer = amp_poll();
#endif
        if (count % SAMPLES_PER_SECOND)
            continue;
#ifdef WCH_USER_MODE
        /* 收齐首批消息再报告模式，便于从串口确认 U 线程确实开始运行。 */
        if (count == SAMPLES_PER_SECOND)
        {
#ifdef WCH_PMP
            wch_log("M/U PMP", 1);
#else
            wch_log("M/U PMP", 0);
#endif
        }
#endif
        wch_log("count", count / SAMPLES_PER_SECOND);
#ifdef WCH_AMP
        wch_log("peer", peer);
#endif
    }
}

/** @brief ThreadX 启动时调用一次。先建通信对象，再启动两个线程和周期定时器。 */
void tx_application_define(void *unused)
{
    (void)unused;
    check(tx_semaphore_create(&pulse, "pulse", 0));
    check(tx_queue_create(&messages, "messages", TX_1_ULONG, storage, sizeof(storage)));
#ifdef WCH_USER_MODE
    check(wch_user_thread_create(&producer, "counter", &counter, producer_stack,
                                 sizeof(producer_stack), 10, 10, TX_NO_TIME_SLICE, TX_AUTO_START));
#else
    check(tx_thread_create(&producer, "counter", count_samples, 0, producer_stack,
                           sizeof(producer_stack), 10, 10, TX_NO_TIME_SLICE, TX_AUTO_START));
#endif
    check(tx_thread_create(&consumer, "printer", print_count, 0, consumer_stack,
                           sizeof(consumer_stack), 5, 5, TX_NO_TIME_SLICE, TX_AUTO_START));
    const ULONG period = TX_TIMER_TICKS_PER_SECOND / SAMPLES_PER_SECOND;
    check(tx_timer_create(&timer, "sample", on_timer, 0, period, period, TX_AUTO_ACTIVATE));
}
