/**
 * SPDX-License-Identifier: Apache-2.0
 * @file amp.c
 * @brief H4 双核 AMP 示例：两核各自推进 IPC/HSEM 握手，每秒输出计数与对端序号。
 */
#include "../example.h"
#include "platform.h"

static TX_THREAD worker;
static _Alignas(16) UCHAR worker_stack[2048];

/** @brief 每 10 ms 轮询一次核间握手，每满 1 秒输出本核秒数和对端进度。 */
static void worker_entry(ULONG input)
{
    ULONG count = input;
    for (;;)
    {
        ULONG peer = 0;
        for (UINT i = 0; i < 100; ++i)
        {
            example_check(tx_thread_sleep(TX_TIMER_TICKS_PER_SECOND / 100u));
            peer = amp_poll();
        }
        wch_log("count", ++count);
        wch_log("peer", peer);
    }
}

/** @brief 内核初始化后调用，创建 AMP 握手线程。
 *  @param first_unused_memory 内核空闲区首地址，本示例使用静态内存。
 */
void tx_application_define(void *first_unused_memory)
{
    (void)first_unused_memory;
    example_init();
    example_check(tx_thread_create(&worker, "worker", worker_entry, 0, worker_stack,
                                   sizeof(worker_stack), 5, 5, TX_NO_TIME_SLICE, TX_AUTO_START));
}
