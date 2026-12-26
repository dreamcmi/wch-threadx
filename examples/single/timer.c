/**
 * SPDX-License-Identifier: Apache-2.0
 * @file timer.c
 * @brief 单核定时器与信号量示例：周期软件定时器每 100 ms 唤醒工作线程。
 */
#include "../example.h"

static TX_TIMER pulse;
static TX_SEMAPHORE ready;
static TX_THREAD worker;
static _Alignas(16) UCHAR worker_stack[TX_MINIMUM_STACK];

/** @brief 在调试器中观察此变量，正常运行时每 100 ms 加 1（每秒增加 10）。 */
volatile ULONG example_count;

/** @brief 定时器回调只释放信号量，不阻塞。 */
static void on_timer(ULONG input)
{
    (void)input;
    example_check(tx_semaphore_put(&ready));
}

/** @brief 等待定时器信号量后更新计数。 */
static void worker_entry(ULONG input)
{
    (void)input;
    for (;;)
    {
        example_check(tx_semaphore_get(&ready, TX_WAIT_FOREVER));
        ++example_count;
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
                                   sizeof(worker_stack), 4, 4, TX_NO_TIME_SLICE, TX_AUTO_START));
    example_check(tx_timer_create(&pulse, "pulse", on_timer, 0, 100, 100, TX_AUTO_ACTIVATE));
}
