/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX 定容循环日志文件示例：文件大小固定，满槽后按头索引回绕覆盖最旧记录。
 */
#include "fx_example_common.h"

#define TAG "FX_RINGLOG"
#define RING_MAGIC 0x52494E47UL /* "RING" */
#define RING_CAPACITY 8u
#define RING_TOTAL_WRITES 14u

typedef struct
{
    ULONG magic;
    ULONG capacity;
    ULONG write_slot;
    ULONG total_written;
} RING_HEADER;

typedef struct
{
    ULONG seq;
    ULONG tick;
    ULONG event_code;
    ULONG value;
    ULONG crc32;
} RING_ENTRY;

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];
static FX_EX_RAM_VOLUME g_vol;
static FX_FILE g_file;

/** @brief 计算第 slot 个日志槽在循环文件中的字节偏移。 */
static ULONG ring_slot_offset(ULONG slot)
{
    return (ULONG)sizeof(RING_HEADER) + (slot * (ULONG)sizeof(RING_ENTRY));
}

/** @brief 初始化定容循环日志文件（预填充头与空槽，后续运行不再增长文件长度）。 */
static void ring_log_init(FX_FILE *file)
{
    RING_HEADER hdr;
    RING_ENTRY empty;

    hdr.magic = RING_MAGIC;
    hdr.capacity = RING_CAPACITY;
    hdr.write_slot = 0u;
    hdr.total_written = 0u;
    memset(&empty, 0, sizeof(empty));

    EXAMPLE_CHECK(fx_file_seek(file, 0u));
    EXAMPLE_CHECK(fx_file_write(file, &hdr, (ULONG)sizeof(hdr)));
    for (ULONG i = 0u; i < RING_CAPACITY; ++i)
    {
        EXAMPLE_CHECK(fx_file_write(file, &empty, (ULONG)sizeof(empty)));
    }
}

/** @brief 在使用盘上容量和索引前独立核对所有字段，拒绝错误偏移或短文件。 */
static void read_header(FX_FILE *file, RING_HEADER *hdr, ULONG expected_total)
{
    ULONG actual = 0u;
    EXAMPLE_ASSERT(file->fx_file_current_file_size == ring_slot_offset(RING_CAPACITY));
    EXAMPLE_CHECK(fx_file_seek(file, 0u));
    EXAMPLE_CHECK(fx_file_read(file, hdr, (ULONG)sizeof(*hdr), &actual));
    EXAMPLE_ASSERT(actual == sizeof(*hdr) && hdr->magic == RING_MAGIC);
    EXAMPLE_ASSERT(hdr->capacity == RING_CAPACITY);
    EXAMPLE_ASSERT(hdr->total_written == expected_total);
    EXAMPLE_ASSERT(hdr->write_slot == expected_total % RING_CAPACITY);
}

/** @brief 向循环文件追加一条记录：先写数据槽，再回写头部索引实现满后覆盖回绕。 */
static void ring_log_append(FX_FILE *file, ULONG previous_total, ULONG event_code, ULONG value)
{
    RING_HEADER hdr;
    RING_ENTRY entry;
    read_header(file, &hdr, previous_total);

    entry.seq = hdr.total_written + 1u;
    entry.tick = tx_time_get();
    entry.event_code = event_code;
    entry.value = value;
    entry.crc32 = fx_ex_crc32_update(0u, &entry, offsetof(RING_ENTRY, crc32));

    /* 写入当前槽位，再更新头索引（取模回绕）。 */
    EXAMPLE_CHECK(fx_file_seek(file, ring_slot_offset(hdr.write_slot)));
    EXAMPLE_CHECK(fx_file_write(file, &entry, (ULONG)sizeof(entry)));

    hdr.write_slot = (hdr.write_slot + 1u) % hdr.capacity;
    hdr.total_written++;
    EXAMPLE_CHECK(fx_file_seek(file, 0u));
    EXAMPLE_CHECK(fx_file_write(file, &hdr, (ULONG)sizeof(hdr)));
}

/** @brief 工作线程入口：写入 14 条记录到 8 槽循环文件，验证文件大小恒定且保留最新 8 条。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    const ULONG fixed_size =
        (ULONG)sizeof(RING_HEADER) + (RING_CAPACITY * (ULONG)sizeof(RING_ENTRY));
    ULONG actual = 0u;

    EXAMPLE_CHECK(fx_ex_ram_volume_format_and_open(&g_vol, "WCH_RING"));
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "RING.LOG"));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "RING.LOG", FX_OPEN_FOR_WRITE));

    ring_log_init(&g_file);
    EXAMPLE_ASSERT(g_file.fx_file_current_file_size == (ULONG64)fixed_size);

    for (ULONG i = 0u; i < RING_TOTAL_WRITES; ++i)
    {
        ring_log_append(&g_file, i, 0x100u + i, (i + 1u) * 10u);
    }
    /* 验证回绕覆写后文件总长度始终锁定为 fixed_size，不额外消耗磁盘空间。 */
    EXAMPLE_ASSERT(g_file.fx_file_current_file_size == (ULONG64)fixed_size);
    EXAMPLE_CHECK(fx_file_close(&g_file));
    EXAMPLE_CHECK(fx_media_flush(&g_vol.media));

    /* 按时间从旧到新回放保留下来的最新 8 条记录（seq = 7 .. 14）。 */
    RING_HEADER hdr;
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "RING.LOG", FX_OPEN_FOR_READ));
    read_header(&g_file, &hdr, RING_TOTAL_WRITES);

    ULONG valid_count = (hdr.total_written < hdr.capacity) ? hdr.total_written : hdr.capacity;
    EXAMPLE_ASSERT(valid_count == RING_CAPACITY);
    ULONG oldest_slot = (hdr.total_written < hdr.capacity) ? 0u : hdr.write_slot;
    ULONG expected_first_seq = hdr.total_written - valid_count + 1u;

    EXAMPLE_LOG_INFO(TAG, "ring size=%lu B total=%lu oldest_slot=%lu retaining seq %lu..%lu",
                     fixed_size, hdr.total_written, oldest_slot, expected_first_seq,
                     hdr.total_written);

    for (ULONG i = 0u; i < valid_count; ++i)
    {
        RING_ENTRY entry;
        ULONG slot = (oldest_slot + i) % hdr.capacity;
        EXAMPLE_CHECK(fx_file_seek(&g_file, ring_slot_offset(slot)));
        EXAMPLE_CHECK(fx_file_read(&g_file, &entry, (ULONG)sizeof(entry), &actual));
        EXAMPLE_ASSERT(actual == (ULONG)sizeof(entry));
        EXAMPLE_ASSERT(entry.seq == expected_first_seq + i);
        EXAMPLE_ASSERT(entry.event_code == 0x100u + entry.seq - 1u);
        EXAMPLE_ASSERT(entry.value == entry.seq * 10u);
        EXAMPLE_ASSERT(entry.crc32 == fx_ex_crc32_update(0u, &entry, offsetof(RING_ENTRY, crc32)));
        EXAMPLE_LOG_INFO(TAG, "  slot=%lu seq=%lu code=0x%lx val=%lu", slot, entry.seq,
                         entry.event_code, entry.value);
    }

    EXAMPLE_CHECK(fx_file_close(&g_file));
    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: RingLog wrap-around verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX 并创建循环日志示例线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    return tx_thread_create(&g_worker_thread, "fx_ring", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
