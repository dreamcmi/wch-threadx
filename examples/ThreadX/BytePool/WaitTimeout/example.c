/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 字节内存池阻塞等待与超时恢复示例：演示超时返回 TX_NO_MEMORY 与释放自动唤醒等待方。
 */
#include "tx_example_common.h"

#define TAG "TX_BYTE_WAIT"

/* 384 字节池在 RV32 下约有 376 字节可用；持有者占用 280 字节后，200 字节申请必须等待释放。 */
#define BYTE_POOL_SIZE 384u
#define HOLDER_ALLOC_BYTES 280u
#define REQUESTER_ALLOC_BYTES 200u

static TX_BYTE_POOL g_byte_pool;
static _Alignas(8) UCHAR g_byte_pool_mem[BYTE_POOL_SIZE];

static TX_SEMAPHORE g_req_start_sem;
static TX_SEMAPHORE g_next_round_sem;

static TX_THREAD g_holder_thread;
static TX_THREAD g_requester_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_holder_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_requester_stack[TX_EX_STACK_SMALL];

/** @brief 内存持有者线程（高优先级）：先占用大块内存 250 ms，再释放并唤醒阻塞中的申请者。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void holder_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    for (;;)
    {
        VOID *held_ptr = TX_NULL;
        ULONG suspended = 0u;

        ++round;

        /* 1. 占用 280 字节，使池中剩余连续空间不足 200 字节。 */
        EXAMPLE_CHECK(tx_byte_allocate(&g_byte_pool, &held_ptr, HOLDER_ALLOC_BYTES, TX_NO_WAIT));
        memset(held_ptr, 0x55, HOLDER_ALLOC_BYTES);

        /* 放行申请者并持有 250 ms：足以覆盖申请者第 1 次 100 ms 超时与第 2 次阻塞挂起。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_req_start_sem));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(250u)));

        /* 此时申请者正处于 TX_BYTE_MEMORY 阻塞态等待 200 字节。 */
        EXAMPLE_CHECK(tx_byte_pool_info_get(&g_byte_pool, TX_NULL, TX_NULL, TX_NULL, TX_NULL,
                                            &suspended, TX_NULL));
        EXAMPLE_ASSERT(suspended == 1u);

        EXAMPLE_LOG_INFO(TAG, "round=%lu holder releasing %u bytes (suspended=%lu)", round,
                         (unsigned)HOLDER_ALLOC_BYTES, suspended);

        /* 2. tx_byte_release() 归还内存后，内核自动为等待列表首线程重新搜索并唤醒之。 */
        EXAMPLE_CHECK(tx_byte_release(held_ptr));
        held_ptr = TX_NULL;

        /* 等待申请者验证并释放内存后开启下一轮。 */
        EXAMPLE_CHECK(tx_semaphore_get(&g_next_round_sem, TX_WAIT_FOREVER));
    }
}

/** @brief 内存申请者线程：先演示 100 ms 超时返回 TX_NO_MEMORY，再阻塞等待直至持有者释放。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void requester_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    for (;;)
    {
        VOID *ptr = TX_NULL;

        EXAMPLE_CHECK(tx_semaphore_get(&g_req_start_sem, TX_WAIT_FOREVER));
        ++round;

        /* 阶段 1：带 100 ms 超时申请 200 字节，期间持有者未释放，应超时返回 TX_NO_MEMORY。 */
        ULONG t0 = tx_time_get();
        UINT status =
            tx_byte_allocate(&g_byte_pool, &ptr, REQUESTER_ALLOC_BYTES, example_ms_to_ticks(100u));
        ULONG tmo_ms = example_ticks_to_ms(example_ticks_elapsed(t0, tx_time_get()));
        EXAMPLE_CHECK_STATUS(status, TX_NO_MEMORY);
        EXAMPLE_LOG_WARN(TAG, "round=%lu alloc %uB timed out (%s) after %lu ms", round,
                         (unsigned)REQUESTER_ALLOC_BYTES, example_tx_status_str(status), tmo_ms);

        /* 阶段 2：改用 400 ms 超时继续等待，约 150 ms 后持有者释放内存将立即唤醒本线程。 */
        t0 = tx_time_get();
        EXAMPLE_CHECK(
            tx_byte_allocate(&g_byte_pool, &ptr, REQUESTER_ALLOC_BYTES, example_ms_to_ticks(400u)));
        ULONG wait_ms = example_ticks_to_ms(example_ticks_elapsed(t0, tx_time_get()));
        EXAMPLE_ASSERT(ptr != TX_NULL);

        memset(ptr, 0xCC, REQUESTER_ALLOC_BYTES);
        EXAMPLE_CHECK(tx_byte_release(ptr));
        ptr = TX_NULL;

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu requester woke & allocated %uB in %lu ms", round,
                         (unsigned)REQUESTER_ALLOC_BYTES, wait_ms);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(250u)));
        EXAMPLE_CHECK(tx_semaphore_put(&g_next_round_sem));
    }
}

/** @brief 创建字节内存池、同步信号量以及持有者/申请者线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_byte_pool_create(&g_byte_pool, "wait_byte_pool", g_byte_pool_mem,
                                      sizeof(g_byte_pool_mem));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_semaphore_create(&g_req_start_sem, "req_start", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_semaphore_create(&g_next_round_sem, "next_round", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_holder_thread, "bp_holder", holder_thread_entry, 0u,
                              g_holder_stack, sizeof(g_holder_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_requester_thread, "bp_req", requester_thread_entry, 0u,
                            g_requester_stack, sizeof(g_requester_stack), TX_EX_PRIO_MEDIUM,
                            TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
}
