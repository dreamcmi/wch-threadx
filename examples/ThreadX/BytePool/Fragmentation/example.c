/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 字节内存池外部碎片演示：交错释放引发大块分配失败、全部释放后惰性合并恢复。
 */
#include "tx_example_common.h"

#define TAG "TX_BYTE_FRAG"

/* 512 字节池（RV32 下去除 8 字节尾哨兵剩余 504 字节）：
   8 块 52 字节各占 52 + 8 = 60 字节，共 480 字节，尾部余 24 字节空闲块。 */
#define BYTE_POOL_SIZE 512u
#define SMALL_COUNT 8u
#define SMALL_BYTES 52u
#define FRAG_TEST_BYTES 128u
#define MERGED_TEST_BYTES 440u

static TX_BYTE_POOL g_byte_pool;
static _Alignas(8) UCHAR g_byte_pool_mem[BYTE_POOL_SIZE];

static TX_THREAD g_demo_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_demo_stack[TX_EX_STACK_SMALL];

/** @brief 外部碎片演示线程：构造棋盘状空闲洞触发 TX_NO_MEMORY，随后全部释放验证惰性合并恢复。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void demo_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;

    for (;;)
    {
        VOID *blocks[SMALL_COUNT];
        VOID *big_ptr = TX_NULL;
        ULONG avail_frag = 0u;
        ULONG frags_frag = 0u;
        ULONG avail_all_free = 0u;
        ULONG frags_before_merge = 0u;
        ULONG avail_merged = 0u;
        ULONG frags_after_merge = 0u;

        memset(blocks, 0, sizeof(blocks));
        ++round;

        /* 步骤 1：连续分配 8 个 52 字节小块，将字节池切分为等距段。 */
        for (ULONG i = 0u; i < SMALL_COUNT; ++i)
        {
            EXAMPLE_CHECK(tx_byte_allocate(&g_byte_pool, &blocks[i], SMALL_BYTES, TX_NO_WAIT));
            memset(blocks[i], (int)(i + 1u), SMALL_BYTES);
        }

        /* 步骤 2：仅释放偶数下标（0、2、4、6），奇数块仍占用，形成互不相邻的棋盘式空洞。 */
        for (ULONG i = 0u; i < SMALL_COUNT; i += 2u)
        {
            EXAMPLE_CHECK(tx_byte_release(blocks[i]));
            blocks[i] = TX_NULL;
        }

        /* 此时剩余总可用字节约 264 字节（超过 128 字节两倍），但单段最大连续空闲仅 52 字节。 */
        EXAMPLE_CHECK(tx_byte_pool_info_get(&g_byte_pool, TX_NULL, &avail_frag, &frags_frag,
                                            TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(avail_frag >= FRAG_TEST_BYTES * 2u);

        /* 尝试申请 128 字节连续内存：因外部碎片无法拼出连续区间，必然返回 TX_NO_MEMORY。 */
        UINT status = tx_byte_allocate(&g_byte_pool, &big_ptr, FRAG_TEST_BYTES, TX_NO_WAIT);
        EXAMPLE_CHECK_STATUS(status, TX_NO_MEMORY);
        EXAMPLE_LOG_WARN(TAG, "round=%lu FRAGMENTED: avail=%luB frags=%lu, alloc %uB -> %s", round,
                         avail_frag, frags_frag, (unsigned)FRAG_TEST_BYTES,
                         example_tx_status_str(status));

        /* 步骤 3：释放剩余奇数块（1、3、5、7）。注意：ThreadX 采用惰性合并，
           tx_byte_release() 仅把块标为空闲而不立刻合并，因此此时 frags 仍保持高位。 */
        for (ULONG i = 1u; i < SMALL_COUNT; i += 2u)
        {
            EXAMPLE_CHECK(tx_byte_release(blocks[i]));
            blocks[i] = TX_NULL;
        }

        EXAMPLE_CHECK(tx_byte_pool_info_get(&g_byte_pool, TX_NULL, &avail_all_free,
                                            &frags_before_merge, TX_NULL, TX_NULL, TX_NULL));

        /* 步骤 4：申请 440 字节大块；内核在搜索空闲链表时自动合并所有相邻空闲碎片并成功分配。 */
        EXAMPLE_CHECK(tx_byte_allocate(&g_byte_pool, &big_ptr, MERGED_TEST_BYTES, TX_NO_WAIT));
        EXAMPLE_ASSERT(big_ptr != TX_NULL);
        memset(big_ptr, 0xEE, MERGED_TEST_BYTES);

        EXAMPLE_CHECK(tx_byte_pool_info_get(&g_byte_pool, TX_NULL, &avail_merged,
                                            &frags_after_merge, TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(frags_after_merge < frags_before_merge);

        /* 归还大块，保持本轮结束时零泄漏。 */
        EXAMPLE_CHECK(tx_byte_release(big_ptr));
        big_ptr = TX_NULL;

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu COALESCED: avail=%luB alloc %uB OK, frags %lu -> %lu",
                         round, avail_all_free, (unsigned)MERGED_TEST_BYTES, frags_before_merge,
                         frags_after_merge);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(550u)));
    }
}

/** @brief 创建 512 字节内存池与外部碎片演示线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_byte_pool_create(&g_byte_pool, "frag_byte_pool", g_byte_pool_mem,
                                      sizeof(g_byte_pool_mem));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_demo_thread, "bp_frag", demo_thread_entry, 0u, g_demo_stack,
                            sizeof(g_demo_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
