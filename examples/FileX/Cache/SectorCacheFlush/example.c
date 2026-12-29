/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX 扇区缓存管理示例：演示脏扇区缓存、fx_media_flush() 落盘与
 * fx_media_cache_invalidate() 失效重载。
 */
#include "fx_example_common.h"

#define TAG "FX_CACHE"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];
static FX_EX_RAM_VOLUME g_vol;
static FX_FILE g_file;
static CHAR g_read_buf[128];

/** @brief 工作线程入口：观察写入、显式刷新、命中读取与缓存失效重载的统计变化。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    static const CHAR k_text[] = "FileX sector cache flush & invalidate test payload";
    const ULONG len = (ULONG)(sizeof(k_text) - 1u);
    ULONG actual = 0u;

    EXAMPLE_CHECK(fx_ex_ram_volume_format_and_open(&g_vol, "WCH_CACHE"));

#ifndef FX_DISABLE_CACHE
    EXAMPLE_LOG_INFO(TAG, "cache configured: %lu sectors (%lu B)",
                     g_vol.media.fx_media_sector_cache_size, g_vol.media.fx_media_memory_size);
#endif

    /* 1. 创建并写入文件，关闭文件后先不刷新介质，观察脏扇区滞留缓存。 */
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "CACHE.TXT"));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "CACHE.TXT", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_write(&g_file, (VOID *)(uintptr_t)k_text, len));
    EXAMPLE_CHECK(fx_file_close(&g_file));

#if !defined(FX_DISABLE_CACHE) && !defined(FX_MEDIA_STATISTICS_DISABLE)
    ULONG dirty_before_flush = g_vol.media.fx_media_sector_cache_dirty_count;
    ULONG drv_writes_before = g_vol.media.fx_media_driver_write_requests;
    EXAMPLE_LOG_INFO(TAG, "before flush: dirty_sectors=%lu driver_writes=%lu", dirty_before_flush,
                     drv_writes_before);
#endif

    /* 2. 调用 fx_media_flush() 强制将所有脏 FAT/目录/数据扇区写回底层驱动。 */
    EXAMPLE_CHECK(fx_media_flush(&g_vol.media));

#if !defined(FX_DISABLE_CACHE) && !defined(FX_MEDIA_STATISTICS_DISABLE)
    EXAMPLE_ASSERT(g_vol.media.fx_media_sector_cache_dirty_count == 0u);
    EXAMPLE_LOG_INFO(TAG, "after flush:  dirty_sectors=%lu driver_writes=%lu",
                     g_vol.media.fx_media_sector_cache_dirty_count,
                     g_vol.media.fx_media_driver_write_requests);
#endif

    /* 3. 连续读取两次同一文件，利用逻辑扇区缓存提升读命中率。 */
    for (UINT pass = 1u; pass <= 2u; ++pass)
    {
        memset(g_read_buf, 0, sizeof(g_read_buf));
        EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "CACHE.TXT", FX_OPEN_FOR_READ));
        EXAMPLE_CHECK(fx_file_read(&g_file, g_read_buf, len, &actual));
        EXAMPLE_CHECK(fx_file_close(&g_file));
        EXAMPLE_ASSERT(actual == len && memcmp(g_read_buf, k_text, len) == 0);
    }

#ifndef FX_MEDIA_STATISTICS_DISABLE
    ULONG hits_before_inv = g_vol.media.fx_media_logical_sector_cache_read_hits;
    ULONG misses_before_inv = g_vol.media.fx_media_logical_sector_cache_read_misses;
    EXAMPLE_LOG_INFO(TAG, "cached reads: hits=%lu misses=%lu", hits_before_inv, misses_before_inv);
#endif

    /* 4. 使所有缓存失效（底层数据若被 DMA/外部修改，可强制重新从介质读取）。 */
    EXAMPLE_CHECK(fx_media_cache_invalidate(&g_vol.media));

    memset(g_read_buf, 0, sizeof(g_read_buf));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "CACHE.TXT", FX_OPEN_FOR_READ));
    EXAMPLE_CHECK(fx_file_read(&g_file, g_read_buf, len, &actual));
    EXAMPLE_CHECK(fx_file_close(&g_file));
    EXAMPLE_ASSERT(actual == len && memcmp(g_read_buf, k_text, len) == 0);

#ifndef FX_MEDIA_STATISTICS_DISABLE
    EXAMPLE_ASSERT(g_vol.media.fx_media_logical_sector_cache_read_misses > misses_before_inv);
    EXAMPLE_LOG_INFO(TAG, "after invalidate reload: hits=%lu misses=%lu",
                     g_vol.media.fx_media_logical_sector_cache_read_hits,
                     g_vol.media.fx_media_logical_sector_cache_read_misses);
#endif

    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: SectorCacheFlush verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX 并创建扇区缓存管理示例线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    return tx_thread_create(&g_worker_thread, "fx_cache", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
