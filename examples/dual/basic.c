/**
 * SPDX-License-Identifier: Apache-2.0
 * @file basic.c
 * @brief H4 单核最简示例：单线程每秒休眠一次并经串口打印计数。
 */
#include "../example.h"
#include "platform.h"

static TX_THREAD worker;
static _Alignas(16) UCHAR worker_stack[2048];

/** @brief 每秒休眠一次，递增计数并输出串口日志。 */
static void worker_entry(ULONG input)
{
    ULONG count = input;
    for (;;)
    {
        example_check(tx_thread_sleep(TX_TIMER_TICKS_PER_SECOND));
        wch_log("count", ++count);
    }
}

/** @brief 内核初始化后调用，创建单个工作线程。
 *  @param first_unused_memory 内核空闲区首地址，本示例使用静态内存。
 */
void tx_application_define(void *first_unused_memory)
{
    (void)first_unused_memory;
    example_init();
    example_check(tx_thread_create(&worker, "worker", worker_entry, 0, worker_stack,
                                   sizeof(worker_stack), 5, 5, TX_NO_TIME_SLICE, TX_AUTO_START));
}
