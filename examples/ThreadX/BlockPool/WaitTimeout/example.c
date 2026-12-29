/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 块内存池阻塞等待与超时处理示例：满载超时返回
 * TX_NO_MEMORY，归还块后立即唤醒等待线程。
 */
#include "tx_example_common.h"

#define TAG "TX_BLK_WAIT"

#define BLOCK_SIZE 48u
#define BLOCK_COUNT 2u

static TX_BLOCK_POOL g_block_pool;
static _Alignas(8) UCHAR g_block_pool_mem[BLOCK_COUNT * (BLOCK_SIZE + sizeof(VOID *))];

static TX_SEMAPHORE g_req_go_sem;
static TX_SEMAPHORE g_next_round_sem;

static TX_THREAD g_holder_thread;
static TX_THREAD g_requester_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_holder_stack[TX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_requester_stack[TX_EX_STACK_SMALL];

/** @brief 块持有者线程（高优先级）：先占满全部 2 个块 250 ms，随后释放以唤醒阻塞中的申请者。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void holder_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    for (;;)
    {
        VOID *blk0 = TX_NULL;
        VOID *blk1 = TX_NULL;
        ULONG avail = 0u;
        ULONG suspended = 0u;

        ++round;

        /* 占满块池中仅有的 2 个内存块。 */
        EXAMPLE_CHECK(tx_block_allocate(&g_block_pool, &blk0, TX_NO_WAIT));
        EXAMPLE_CHECK(tx_block_allocate(&g_block_pool, &blk1, TX_NO_WAIT));
        memset(blk0, 0x11, BLOCK_SIZE);
        memset(blk1, 0x22, BLOCK_SIZE);

        /* 通知申请者开始测试，自身持有 250 ms。 */
        EXAMPLE_CHECK(tx_semaphore_put(&g_req_go_sem));
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(250u)));

        /* 核对池已空且有 1 个线程正挂起等待内存块。 */
        EXAMPLE_CHECK(tx_block_pool_info_get(&g_block_pool, TX_NULL, &avail, TX_NULL, TX_NULL,
                                             &suspended, TX_NULL));
        EXAMPLE_ASSERT(avail == 0u);
        EXAMPLE_ASSERT(suspended == 1u);

        EXAMPLE_LOG_INFO(TAG, "round=%lu holder releasing blk0=%p (suspended=%lu)", round,
                         (const void *)blk0, suspended);

        /* 释放 blk0 时，内核直接将该块指针交给等待队列首线程并唤醒之，不经空闲链表中转。 */
        EXAMPLE_CHECK(tx_block_release(blk0));
        blk0 = TX_NULL;
        EXAMPLE_CHECK(tx_block_release(blk1));
        blk1 = TX_NULL;

        EXAMPLE_CHECK(tx_semaphore_get(&g_next_round_sem, TX_WAIT_FOREVER));
    }
}

/** @brief 块申请者线程：先验证 100 ms 超时返回 TX_NO_MEMORY，再阻塞等待持有者释放。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void requester_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    for (;;)
    {
        VOID *blk = TX_NULL;
        ULONG avail = 0u;

        EXAMPLE_CHECK(tx_semaphore_get(&g_req_go_sem, TX_WAIT_FOREVER));
        ++round;

        /* 阶段 1：带 100 ms 超时申请，块池持续为空，超时返回 TX_NO_MEMORY。 */
        ULONG t0 = tx_time_get();
        UINT status = tx_block_allocate(&g_block_pool, &blk, example_ms_to_ticks(100u));
        ULONG tmo_ms = example_ticks_to_ms(example_ticks_elapsed(t0, tx_time_get()));
        EXAMPLE_CHECK_STATUS(status, TX_NO_MEMORY);
        EXAMPLE_LOG_WARN(TAG, "round=%lu allocate timed out (%s) after %lu ms", round,
                         example_tx_status_str(status), tmo_ms);

        /* 阶段 2：改用 400 ms 超时等待，约 150 ms 后持有者释放 blk0 立即唤醒本线程。 */
        t0 = tx_time_get();
        EXAMPLE_CHECK(tx_block_allocate(&g_block_pool, &blk, example_ms_to_ticks(400u)));
        ULONG wait_ms = example_ticks_to_ms(example_ticks_elapsed(t0, tx_time_get()));
        EXAMPLE_ASSERT(blk != TX_NULL);

        memset(blk, 0x33, BLOCK_SIZE);
        const void *got_addr = (const void *)blk;
        EXAMPLE_CHECK(tx_block_release(blk));
        blk = TX_NULL;

        EXAMPLE_CHECK(tx_block_pool_info_get(&g_block_pool, TX_NULL, &avail, TX_NULL, TX_NULL,
                                             TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(avail == BLOCK_COUNT);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu requester woke with blk=%p in %lu ms (avail=%lu)", round,
                         got_addr, wait_ms, avail);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(250u)));
        EXAMPLE_CHECK(tx_semaphore_put(&g_next_round_sem));
    }
}

/** @brief 创建 2 块固定块池、同步信号量以及持有者/申请者线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_block_pool_create(&g_block_pool, "wait_blk_pool", BLOCK_SIZE, g_block_pool_mem,
                                       sizeof(g_block_pool_mem));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_semaphore_create(&g_req_go_sem, "blk_req_go", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_semaphore_create(&g_next_round_sem, "blk_next", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_holder_thread, "blk_holder", holder_thread_entry, 0u,
                              g_holder_stack, sizeof(g_holder_stack), TX_EX_PRIO_HIGH,
                              TX_EX_PRIO_HIGH, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_requester_thread, "blk_req", requester_thread_entry, 0u,
                            g_requester_stack, sizeof(g_requester_stack), TX_EX_PRIO_MEDIUM,
                            TX_EX_PRIO_MEDIUM, TX_NO_TIME_SLICE, TX_AUTO_START);
}
