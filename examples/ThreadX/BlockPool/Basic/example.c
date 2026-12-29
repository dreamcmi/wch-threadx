/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 块内存池基础示例：演示固定大小对象的 O(1) 确定性分配、无外部碎片与状态查询。
 */
#include "tx_example_common.h"

#define TAG "TX_BLK_BASIC"

#define BLOCK_SIZE 64u
#define BLOCK_COUNT 6u

static TX_BLOCK_POOL g_block_pool;
/* 每个块额外消耗 sizeof(VOID *) 的隐藏链表指针头，确保精确切出 BLOCK_COUNT 个块。 */
static _Alignas(8) UCHAR g_block_pool_mem[BLOCK_COUNT * (BLOCK_SIZE + sizeof(VOID *))];

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[TX_EX_STACK_SMALL];

/** @brief 工作线程：验证满额 O(1) 分配、耗尽检测、交错释放后再分配零碎片特性。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;
    ULONG total_blocks = 0u;
    ULONG avail_blocks = 0u;

    EXAMPLE_CHECK(tx_block_pool_info_get(&g_block_pool, TX_NULL, &avail_blocks, &total_blocks,
                                         TX_NULL, TX_NULL, TX_NULL));
    EXAMPLE_ASSERT(total_blocks == BLOCK_COUNT);
    EXAMPLE_ASSERT(avail_blocks == BLOCK_COUNT);
    EXAMPLE_LOG_INFO(TAG, "block pool ready: block_size=%u total=%lu", (unsigned)BLOCK_SIZE,
                     total_blocks);

    for (;;)
    {
        VOID *blocks[BLOCK_COUNT];
        VOID *overflow_ptr = TX_NULL;
        memset(blocks, 0, sizeof(blocks));
        ++round;

        /* 1. 一次性以 O(1) 复杂度分配全部 6 个固定块，并记录总周期耗时。 */
        ULONG c0 = example_platform_cycle_get();
        for (ULONG i = 0u; i < BLOCK_COUNT; ++i)
        {
            EXAMPLE_CHECK(tx_block_allocate(&g_block_pool, &blocks[i], TX_NO_WAIT));
            memset(blocks[i], (int)(0xA0u + i), BLOCK_SIZE);
        }
        ULONG alloc_us = example_cycles_to_us(c0, example_platform_cycle_get());

        /* 2. 池空后再次非阻塞申请立即返回 TX_NO_MEMORY。 */
        EXAMPLE_CHECK_STATUS(tx_block_allocate(&g_block_pool, &overflow_ptr, TX_NO_WAIT),
                             TX_NO_MEMORY);
        EXAMPLE_CHECK(tx_block_pool_info_get(&g_block_pool, TX_NULL, &avail_blocks, TX_NULL,
                                             TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(avail_blocks == 0u);

        /* 3. 交错释放偶数下标（0、2、4），再立刻申请 3 块：块池无外部碎片，必然全部成功。 */
        for (ULONG i = 0u; i < BLOCK_COUNT; i += 2u)
        {
            EXAMPLE_CHECK(tx_block_release(blocks[i]));
            blocks[i] = TX_NULL;
        }
        for (ULONG i = 0u; i < BLOCK_COUNT; i += 2u)
        {
            EXAMPLE_CHECK(tx_block_allocate(&g_block_pool, &blocks[i], TX_NO_WAIT));
            memset(blocks[i], (int)(0xB0u + i), BLOCK_SIZE);
        }

        /* 4. 全部归还并验证可用块数完全恢复。 */
        for (ULONG i = 0u; i < BLOCK_COUNT; ++i)
        {
            EXAMPLE_CHECK(tx_block_release(blocks[i]));
            blocks[i] = TX_NULL;
        }

        EXAMPLE_CHECK(tx_block_pool_info_get(&g_block_pool, TX_NULL, &avail_blocks, &total_blocks,
                                             TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(avail_blocks == BLOCK_COUNT);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(
            TAG, "round=%lu alloc %u blocks in %lu us, interleaved reuse OK (avail=%lu/%lu)", round,
            (unsigned)BLOCK_COUNT, alloc_us, avail_blocks, total_blocks);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(500u)));
    }
}

/** @brief 创建固定块内存池与演示线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_block_pool_create(&g_block_pool, "basic_blk_pool", BLOCK_SIZE,
                                       g_block_pool_mem, sizeof(g_block_pool_mem));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_worker_thread, "blk_basic", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
