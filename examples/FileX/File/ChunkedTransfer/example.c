/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX 大文件分块传输与校验示例：按 256 B 分块写入 4 KiB，按非对齐 192 B 分块读回并校验
 * CRC-32。
 */
#include "fx_example_common.h"

#define TAG "FX_CHUNKED"
#define XFER_TOTAL_BYTES 4096u
#define XFER_WRITE_CHUNK 256u
#define XFER_READ_CHUNK 192u

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];
static FX_EX_RAM_VOLUME g_vol;
static FX_FILE g_file;
static UCHAR g_chunk_buf[XFER_WRITE_CHUNK];

/** @brief 按字节偏移生成确定性伪随机测试字节，便于无需整块缓存即可逐字节核对。 */
static UCHAR pattern_byte(ULONG offset)
{
    return (UCHAR)(((offset * 37u) ^ (offset >> 3u) ^ 0x5Au) & 0xFFu);
}

/** @brief 工作线程入口：流式分块写入 4 KiB 数据并累计 CRC，再以不同分块长度读回逐字节与 CRC 校验。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG write_crc = 0u;
    ULONG read_crc = 0u;
    ULONG written = 0u;
    ULONG read_total = 0u;

    EXAMPLE_CHECK(fx_ex_ram_volume_format_and_open(&g_vol, "WCH_CHUNK"));
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "IMAGE.BIN"));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "IMAGE.BIN", FX_OPEN_FOR_WRITE));

    /* 1. 使用 256 B 缓冲分 16 次流式写入 4096 B（跨 8 个扇区）。 */
    while (written < XFER_TOTAL_BYTES)
    {
        ULONG step = XFER_TOTAL_BYTES - written;
        if (step > XFER_WRITE_CHUNK)
        {
            step = XFER_WRITE_CHUNK;
        }
        for (ULONG i = 0u; i < step; ++i)
        {
            g_chunk_buf[i] = pattern_byte(written + i);
        }
        write_crc = fx_ex_crc32_update(write_crc, g_chunk_buf, step);
        EXAMPLE_CHECK(fx_file_write(&g_file, g_chunk_buf, step));
        written += step;
    }
    EXAMPLE_CHECK(fx_file_close(&g_file));
    EXAMPLE_CHECK(fx_media_flush(&g_vol.media));
    EXAMPLE_LOG_INFO(TAG, "wrote %lu B in %u B chunks, crc32=0x%08lx", written, XFER_WRITE_CHUNK,
                     write_crc);

    /* 2. 使用与扇区边界非整除的 192 B 分块读回，覆盖跨扇区拼接与尾块短读。 */
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "IMAGE.BIN", FX_OPEN_FOR_READ));
    for (;;)
    {
        ULONG actual = 0u;
        UINT status = fx_file_read(&g_file, g_chunk_buf, XFER_READ_CHUNK, &actual);
        if (status == FX_END_OF_FILE)
        {
            break;
        }
        EXAMPLE_CHECK(status);
        EXAMPLE_ASSERT(actual > 0u);
        for (ULONG i = 0u; i < actual; ++i)
        {
            EXAMPLE_ASSERT(g_chunk_buf[i] == pattern_byte(read_total + i));
        }
        read_crc = fx_ex_crc32_update(read_crc, g_chunk_buf, actual);
        read_total += actual;
    }
    EXAMPLE_CHECK(fx_file_close(&g_file));

    EXAMPLE_ASSERT(read_total == XFER_TOTAL_BYTES);
    EXAMPLE_ASSERT(read_crc == write_crc);
    EXAMPLE_LOG_INFO(TAG, "read %lu B in %u B chunks, crc32=0x%08lx (MATCH)", read_total,
                     XFER_READ_CHUNK, read_crc);

    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: ChunkedTransfer verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX 并创建分块传输示例线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    return tx_thread_create(&g_worker_thread, "fx_chunk", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
