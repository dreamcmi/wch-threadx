/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief ThreadX 字节内存池耗尽检测（TX_NO_MEMORY）与安全降级释放示例。
 */
#include "tx_example_common.h"

#define TAG "TX_BYTE_EXH"

#define BYTE_POOL_SIZE 512u
#define CHUNK_BYTES 64u
#define MAX_SLOTS 16u

static TX_BYTE_POOL g_byte_pool;
static _Alignas(8) UCHAR g_byte_pool_mem[BYTE_POOL_SIZE];

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[TX_EX_STACK_SMALL];

/** @brief 安全释放数组指定区间内的有效指针并置空，避免重复释放。
 *  @param slots 指针数组。
 *  @param from 起始下标（含）。
 *  @param to 结束下标（不含）。
 */
static void release_range(VOID **slots, ULONG from, ULONG to)
{
    for (ULONG i = from; i < to; ++i)
    {
        if (slots[i] != TX_NULL)
        {
            EXAMPLE_CHECK(tx_byte_release(slots[i]));
            slots[i] = TX_NULL;
        }
    }
}

/** @brief 工作线程：持续申请直至触发 TX_NO_MEMORY，再按降级策略释放部分缓存恢复分配能力。
 *  @param thread_input 线程入口参数（本例未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG round = 0u;
    ULONG initial_avail = 0u;

    EXAMPLE_CHECK(tx_byte_pool_info_get(&g_byte_pool, TX_NULL, &initial_avail, TX_NULL, TX_NULL,
                                        TX_NULL, TX_NULL));

    for (;;)
    {
        VOID *chunks[MAX_SLOTS];
        ULONG allocated = 0u;
        UINT last_status = TX_SUCCESS;
        ULONG avail = 0u;
        ULONG frags = 0u;

        memset(chunks, 0, sizeof(chunks));
        ++round;

        /* 1. 持续非阻塞申请 64 字节块直到池耗尽（RV32 下 512 字节池可容纳 7 块）。 */
        while (allocated < MAX_SLOTS)
        {
            VOID *ptr = TX_NULL;
            last_status = tx_byte_allocate(&g_byte_pool, &ptr, CHUNK_BYTES, TX_NO_WAIT);
            if (last_status != TX_SUCCESS)
            {
                break;
            }
            memset(ptr, (int)(allocated & 0xFFu), CHUNK_BYTES);
            chunks[allocated] = ptr;
            ++allocated;
        }

        /* 2. 确认准确捕获耗尽状态码 TX_NO_MEMORY，而非越界或崩溃。 */
        EXAMPLE_CHECK_STATUS(last_status, TX_NO_MEMORY);
        EXAMPLE_ASSERT(allocated > 0u && allocated < MAX_SLOTS);

        EXAMPLE_CHECK(tx_byte_pool_info_get(&g_byte_pool, TX_NULL, &avail, &frags, TX_NULL, TX_NULL,
                                            TX_NULL));
        EXAMPLE_LOG_WARN(TAG, "round=%lu exhausted at %lu chunks (%s) rem_avail=%lu frags=%lu",
                         round, allocated, example_tx_status_str(last_status), avail, frags);

        /* 3. 安全降级策略：释放前半部分低优先级缓存，腾出空间保障关键请求分配成功。 */
        ULONG reclaim_count = (allocated > 1u) ? (allocated / 2u) : 1u;
        release_range(chunks, 0u, reclaim_count);

        VOID *critical_buf = TX_NULL;
        EXAMPLE_CHECK(tx_byte_allocate(&g_byte_pool, &critical_buf, CHUNK_BYTES, TX_NO_WAIT));
        EXAMPLE_ASSERT(critical_buf != TX_NULL);
        memset(critical_buf, 0xA5, CHUNK_BYTES);

        /* 4. 本轮结束前归还全部已分配块，保证长期运行零内存泄漏。 */
        EXAMPLE_CHECK(tx_byte_release(critical_buf));
        critical_buf = TX_NULL;
        release_range(chunks, reclaim_count, allocated);

        EXAMPLE_CHECK(tx_byte_pool_info_get(&g_byte_pool, TX_NULL, &avail, TX_NULL, TX_NULL,
                                            TX_NULL, TX_NULL));
        EXAMPLE_ASSERT(avail == initial_avail);

        example_platform_heartbeat(round);
        EXAMPLE_LOG_INFO(TAG, "round=%lu degraded release=%lu -> critical alloc OK, restored=%lu",
                         round, reclaim_count, avail);

        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(500u)));
    }
}

/** @brief 创建 512 字节静态字节内存池及耗尽检测线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    UINT status = tx_byte_pool_create(&g_byte_pool, "exh_byte_pool", g_byte_pool_mem,
                                      sizeof(g_byte_pool_mem));
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_worker_thread, "bp_exh", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), TX_EX_PRIO_MEDIUM, TX_EX_PRIO_MEDIUM,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
