/**
 * SPDX-License-Identifier: Apache-2.0
 * @file timer.c
 * @brief H4 定时器与信号量示例：周期软件定时器每秒唤醒工作线程并打印计数。
 */
#include "../example.h"
#include "platform.h"

static TX_TIMER pulse;
static TX_SEMAPHORE ready;
static TX_THREAD worker;
static _Alignas(16) UCHAR worker_stack[2048];

/** @brief 定时器回调只释放信号量，不阻塞或打印。 */
static void on_timer(ULONG input)
{
    (void)input;
    example_check(tx_semaphore_put(&ready));
}

/** @brief 收到信号量后递增计数并输出串口日志。 */
static void worker_entry(ULONG input)
{
    ULONG count = input;
    for (;;)
    {
        example_check(tx_semaphore_get(&ready, TX_WAIT_FOREVER));
        wch_log("count", ++count);
    }
}

/** @brief 内核初始化后调用，创建信号量、工作线程与周期定时器。
 *  @param first_unused_memory 内核空闲区首地址，本示例使用静态内存。
 */
void tx_application_define(void *first_unused_memory)
{
    (void)first_unused_memory;
    example_init();
    example_check(tx_semaphore_create(&ready, "ready", 0));
    example_check(tx_thread_create(&worker, "worker", worker_entry, 0, worker_stack,
                                   sizeof(worker_stack), 5, 5, TX_NO_TIME_SLICE, TX_AUTO_START));
    example_check(tx_timer_create(&pulse, "pulse", on_timer, 0, TX_TIMER_TICKS_PER_SECOND,
                                  TX_TIMER_TICKS_PER_SECOND, TX_AUTO_ACTIVATE));
}
