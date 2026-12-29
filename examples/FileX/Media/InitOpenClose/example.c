/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX 介质初始化、打开与关闭示例：演示 fx_system_initialize() 与介质完整生命周期。
 */
#include "fx_example_common.h"

#define TAG "FX_INIT_OPEN"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];
static FX_EX_RAM_VOLUME g_vol;

/** @brief 工作线程入口：在线程上下文中完成 RAM Disk 格式化、打开、状态检查、关闭与重挂载。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_LOG_INFO(TAG, "Step 1: format and open RAM disk (%u sectors x %u B)", FX_EX_RAM_SECTORS,
                     FX_EX_SECTOR_SIZE);
    EXAMPLE_CHECK(fx_ex_ram_volume_format_and_open(&g_vol, "WCH_INIT"));

    EXAMPLE_ASSERT(g_vol.media.fx_media_id == FX_MEDIA_ID);
    EXAMPLE_LOG_INFO(
        TAG, "opened: sectors=%lu bps=%u spc=%u free_clusters=%lu",
        (ULONG)g_vol.media.fx_media_total_sectors, g_vol.media.fx_media_bytes_per_sector,
        g_vol.media.fx_media_sectors_per_cluster, g_vol.media.fx_media_available_clusters);

    /* 关闭介质并校验控制块状态转为 FX_MEDIA_CLOSED_ID。 */
    EXAMPLE_CHECK(fx_media_close(&g_vol.media));
    EXAMPLE_ASSERT(g_vol.media.fx_media_id == FX_MEDIA_CLOSED_ID);
    EXAMPLE_LOG_INFO(TAG, "Step 2: media closed cleanly");

    /* 不重新格式化，直接重新打开已有 FAT 卷。 */
    EXAMPLE_CHECK(fx_ex_ram_volume_open(&g_vol));
    EXAMPLE_ASSERT(g_vol.media.fx_media_id == FX_MEDIA_ID);
    EXAMPLE_LOG_INFO(TAG, "Step 3: media reopened without reformat");

    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: InitOpenClose complete");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX 系统状态并创建工作线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    /* FileX 内部会使用互斥量与时钟定时器，须在调度前调用 fx_system_initialize()，
       而具体介质/文件 API 必须在 ThreadX 线程内调用。 */
    fx_system_initialize();

    return tx_thread_create(&g_worker_thread, "fx_init_open", worker_thread_entry, 0u,
                            g_worker_stack, sizeof(g_worker_stack), FX_EX_THREAD_PRIO,
                            FX_EX_THREAD_PRIO, TX_NO_TIME_SLICE, TX_AUTO_START);
}
