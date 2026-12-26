/**
 * SPDX-License-Identifier: Apache-2.0
 * @file basic.c
 * @brief 单核最简示例：单线程周期休眠并递增计数器。
 */
#include "../example.h"

static TX_THREAD worker;
static _Alignas(16) UCHAR worker_stack[TX_MINIMUM_STACK];

/** @brief 在调试器中观察此变量，正常运行时每 100 ms 加 1（每秒增加 10）。 */
volatile ULONG example_count;

/** @brief 周期休眠 100 ms 后递增计数。 */
static void worker_entry(ULONG input)
{
    (void)input;
    for (;;)
    {
        example_check(tx_thread_sleep(100));
        ++example_count;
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
                                   sizeof(worker_stack), 4, 4, TX_NO_TIME_SLICE, TX_AUTO_START));
}
