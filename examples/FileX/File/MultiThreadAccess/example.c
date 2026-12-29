/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX 多线程并发访问示例：两工作线程共享同一 FX_MEDIA 并发读写各自独立文件。
 */
#include "fx_example_common.h"

#define TAG "FX_MT_ACCESS"

#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 24)
#define MT_COORD_STACK 1280u
#define MT_WORKER_STACK 1024u
#else
#define MT_COORD_STACK 1536u
#define MT_WORKER_STACK 1280u
#endif

#define MT_RECORDS_PER_THREAD 16u
#define MT_EVT_START 0x01UL
#define MT_EVT_A_DONE 0x02UL
#define MT_EVT_B_DONE 0x04UL

typedef struct
{
    ULONG thread_id;
    ULONG seq;
    ULONG tick;
    ULONG checksum;
} MT_RECORD;

static TX_THREAD g_coord_thread;
static TX_THREAD g_worker_a;
static TX_THREAD g_worker_b;
static EXAMPLE_STACK_ALIGN UCHAR g_coord_stack[MT_COORD_STACK];
static EXAMPLE_STACK_ALIGN UCHAR g_stack_a[MT_WORKER_STACK];
static EXAMPLE_STACK_ALIGN UCHAR g_stack_b[MT_WORKER_STACK];

static TX_EVENT_FLAGS_GROUP g_events;
static FX_EX_RAM_VOLUME g_vol;
static FX_FILE g_file_a;
static FX_FILE g_file_b;

/** @brief 计算记录校验和。 */
static ULONG mt_record_checksum(const MT_RECORD *rec)
{
    return (rec->thread_id * 0x10001UL) ^ (rec->seq * 0x9E3779B9UL) ^ rec->tick ^ 0xA5A55A5AUL;
}

/** @brief 并发写线程通用入口：向各自专属文件顺序写入 16 条带校验的二进制记录。
 *  @param thread_input 线程编号（1 表示 A，2 表示 B）。
 */
static void writer_thread_entry(ULONG thread_input)
{
    ULONG actual_flags = 0u;
    FX_FILE *file = (thread_input == 1u) ? &g_file_a : &g_file_b;
    CHAR *name = (thread_input == 1u) ? "TASK_A.BIN" : "TASK_B.BIN";
    ULONG done_flag = (thread_input == 1u) ? MT_EVT_A_DONE : MT_EVT_B_DONE;

    /* 等待协调线程完成介质格式化与文件创建。 */
    EXAMPLE_CHECK(
        tx_event_flags_get(&g_events, MT_EVT_START, TX_AND, &actual_flags, TX_WAIT_FOREVER));

    /* 两线程并发调用 FileX API：内部由 FX_MEDIA 的 fx_media_protect 互斥量自动串行保护。 */
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, file, name, FX_OPEN_FOR_WRITE));
    for (ULONG seq = 0u; seq < MT_RECORDS_PER_THREAD; ++seq)
    {
        MT_RECORD rec;
        rec.thread_id = thread_input;
        rec.seq = seq;
        rec.tick = tx_time_get();
        rec.checksum = mt_record_checksum(&rec);

        EXAMPLE_CHECK(fx_file_write(file, &rec, (ULONG)sizeof(rec)));
        /* 打开阶段已验证锁等待。这里让两个同优先级线程交替写入记录。 */
        tx_thread_relinquish();
    }
    EXAMPLE_CHECK(fx_file_close(file));

    EXAMPLE_LOG_INFO(TAG, "worker %lu finished writing %u records to %s", thread_input,
                     MT_RECORDS_PER_THREAD, name);
    EXAMPLE_CHECK(tx_event_flags_set(&g_events, done_flag, TX_OR));
}

/** @brief 校验单个文件内所有记录的线程号、序号与校验和。 */
static void verify_file(CHAR *name, ULONG expected_tid)
{
    ULONG actual = 0u;
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file_a, name, FX_OPEN_FOR_READ));
    EXAMPLE_ASSERT(g_file_a.fx_file_current_file_size == MT_RECORDS_PER_THREAD * sizeof(MT_RECORD));
    for (ULONG seq = 0u; seq < MT_RECORDS_PER_THREAD; ++seq)
    {
        MT_RECORD rec;
        EXAMPLE_CHECK(fx_file_read(&g_file_a, &rec, (ULONG)sizeof(rec), &actual));
        EXAMPLE_ASSERT(actual == (ULONG)sizeof(rec));
        EXAMPLE_ASSERT(rec.thread_id == expected_tid);
        EXAMPLE_ASSERT(rec.seq == seq);
        EXAMPLE_ASSERT(rec.checksum == mt_record_checksum(&rec));
    }
    EXAMPLE_CHECK(fx_file_close(&g_file_a));
    EXAMPLE_LOG_INFO(TAG, "verified %s (%u records intact)", name, MT_RECORDS_PER_THREAD);
}

/** @brief 协调线程入口：准备卷与文件、放行双写线程、汇总回读校验。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void coord_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG actual_flags = 0u;

    EXAMPLE_CHECK(fx_ex_ram_volume_format_and_open(&g_vol, "WCH_MT"));
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "TASK_A.BIN"));
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "TASK_B.BIN"));

    /* 同步 RAM 驱动通常不会阻塞。先持有介质锁，确认两个 fx_file_open 均在等待。
     * 持锁期间协调线程不调用 FileX，等待有上限，释放后才检查结果。 */
    TX_MUTEX *lock = &g_vol.media.fx_media_protect;
    EXAMPLE_CHECK(tx_mutex_get(lock, TX_NO_WAIT));
    EXAMPLE_CHECK(tx_event_flags_set(&g_events, MT_EVT_START, TX_OR));
    ULONG waiting = 0u;
    TX_THREAD *owner = TX_NULL;
    for (ULONG i = 0u; i < example_ms_to_ticks(500u) && waiting < 2u; ++i)
    {
        EXAMPLE_CHECK(tx_thread_sleep(1u));
        EXAMPLE_CHECK(
            tx_mutex_info_get(lock, TX_NULL, TX_NULL, &owner, TX_NULL, &waiting, TX_NULL));
    }
    EXAMPLE_CHECK(tx_mutex_put(lock));
    EXAMPLE_ASSERT(owner == &g_coord_thread && waiting == 2u);
    EXAMPLE_LOG_INFO(TAG, "fx_media_protect: waiting writers=%lu", waiting);
    EXAMPLE_CHECK(tx_event_flags_get(&g_events, MT_EVT_A_DONE | MT_EVT_B_DONE, TX_AND_CLEAR,
                                     &actual_flags, example_ms_to_ticks(5000u)));

    EXAMPLE_CHECK(fx_media_flush(&g_vol.media));
    verify_file("TASK_A.BIN", 1u);
    verify_file("TASK_B.BIN", 2u);

    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: MultiThreadAccess verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX、事件组以及协调/并发读写线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    UINT status = tx_event_flags_create(&g_events, "fx_mt_ev");
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_coord_thread, "fx_coord", coord_thread_entry, 0u, g_coord_stack,
                              sizeof(g_coord_stack), FX_EX_THREAD_PRIO - 1u, FX_EX_THREAD_PRIO - 1u,
                              TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_worker_a, "fx_wr_a", writer_thread_entry, 1u, g_stack_a,
                              sizeof(g_stack_a), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                              TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_worker_b, "fx_wr_b", writer_thread_entry, 2u, g_stack_b,
                            sizeof(g_stack_b), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
