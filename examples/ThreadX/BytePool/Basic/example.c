/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 字节内存池基础示例：演示静态创建、变长分配、数据校验、状态查询与安全释放。
 */
#include "tx_example_common.h"

#define TAG "TX_BYTE_BASIC"

#define BYTE_POOL_SIZE 1024u

static TX_BYTE_POOL g_byte_pool;
/* 字节池底层缓冲区需按 ALIGN_TYPE（至少 4 字节，推荐 8 字节）对齐。 */
static _Alignas(8) UCHAR g_byte_pool_mem[BYTE_POOL_SIZE];

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[TX_EX_STACK_SMALL];

/** @brief 校验缓冲区内所有字节是否均等于预期填充值。
 *  @param buf 缓冲区首地址。
 *  @param len 字节长度。
 *  @param pattern 期望字节值。
 */
static void verify_pattern(const UCHAR *buf, ULONG len, UCHAR pattern)
{
    for (ULONG i = 0u; i < len; ++i)
    {
        EXAMPLE_ASSERT(buf[i] == pattern);
    }
}

/** @brief 工作线程：每轮申请 3 块不同长度的内存，写入并校验数据后再逐一归还字节池。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;
    ULONG initial_avail = 0u;
    ULONG initial_frags = 0u;

    EXAMPLE_CHECK(tx_byte_pool_info_get(&g_byte_pool, TX_NULL, &initial_avail, &initial_frags,
                                        TX_NULL, TX_NULL, TX_NULL));
    EXAMPLE_LOG_INFO(TAG, "pool created: size=%u avail=%lu frags=%lu", (unsigned)BYTE_POOL_SIZE,
                     initial_avail, initial_frags);

    for (;;)
    {
        VOID *small_ptr = TX_NULL;
        VOID *medium_ptr = TX_NULL;
        VOID *large_ptr = TX_NULL;
        ULONG avail_used = 0u;
        ULONG frags_used = 0u;
        ULONG avail_freed = 0u;
        ULONG frags_freed = 0u;

        ++round;

        /* 1. 申请三块长度不同的变长内存（32 / 96 / 200 字节）。
           注意：每块实际消耗还会加上 2 个字（RV32 为 8 字节）的内部管理头。 */
        EXAMPLE_CHECK(tx_byte_allocate(&g_byte_pool, &small_ptr, 32u, TX_NO_WAIT));
        EXAMPLE_CHECK(tx_byte_allocate(&g_byte_pool, &medium_ptr, 96u, TX_NO_WAIT));
        EXAMPLE_CHECK(tx_byte_allocate(&g_byte_pool, &large_ptr, 200u, TX_NO_WAIT));

        memset(small_ptr, (int)(0x10u + (round & 0x0Fu)), 32u);
        memset(medium_ptr, (int)(0x20u + (round & 0x0Fu)), 96u);
        memset(large_ptr, (int)(0x30u + (round & 0x0Fu)), 200u);

        EXAMPLE_CHECK(tx_byte_pool_info_get(&g_byte_pool, TX_NULL, &avail_used, &frags_used,
                                            TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(avail_used < initial_avail);

        /* 2. 校验三块内存互不重叠且内容完好。 */
        verify_pattern((const UCHAR *)small_ptr, 32u, (UCHAR)(0x10u + (round & 0x0Fu)));
        verify_pattern((const UCHAR *)medium_ptr, 96u, (UCHAR)(0x20u + (round & 0x0Fu)));
        verify_pattern((const UCHAR *)large_ptr, 200u, (UCHAR)(0x30u + (round & 0x0Fu)));

        /* 3. 依次归还并置空指针防二次释放；tx_byte_release() 从块头自动识别所属池。 */
        EXAMPLE_CHECK(tx_byte_release(medium_ptr));
        medium_ptr = TX_NULL;
        EXAMPLE_CHECK(tx_byte_release(small_ptr));
        small_ptr = TX_NULL;
        EXAMPLE_CHECK(tx_byte_release(large_ptr));
        large_ptr = TX_NULL;

        /* 释放后 available_bytes 立即恢复初始值；相邻空闲碎片会在下次分配搜索时惰性合并。 */
        EXAMPLE_CHECK(tx_byte_pool_info_get(&g_byte_pool, TX_NULL, &avail_freed, &frags_freed,
                                            TX_NULL, TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(avail_freed == initial_avail);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu used_avail=%lu(frags=%lu) -> freed_avail=%lu(frags=%lu)",
                         round, avail_used, frags_used, avail_freed, frags_freed);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(500u)));
    }
}

/** @brief 创建 1024 字节静态字节内存池与工作线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_byte_pool_create(&g_byte_pool, "basic_byte_pool", g_byte_pool_mem,
                                      sizeof(g_byte_pool_mem));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_worker_thread, "bp_basic", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
