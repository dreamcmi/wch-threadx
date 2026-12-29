/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX 剩余空间查询示例：演示 32 位与 64 位剩余空间 API 及文件写入/删除前后的容量变化。
 */
#include "fx_example_common.h"

#define TAG "FX_FREE_SPACE"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];
static FX_EX_RAM_VOLUME g_vol;
static FX_FILE g_file;
static UCHAR g_payload[1024];

/** @brief 工作线程入口：对比空盘、写入 2 簇文件和删除文件三个阶段的剩余字节数。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG free_initial = 0u;
    ULONG free_after_write = 0u;
    ULONG free_after_delete = 0u;
    ULONG64 free_ext = 0u;

    EXAMPLE_CHECK(fx_ex_ram_volume_format_and_open(&g_vol, "WCH_SPACE"));

    /* 同时调用 32 位与 64 位空间查询接口，确保两者一致。 */
    EXAMPLE_CHECK(fx_media_space_available(&g_vol.media, &free_initial));
    EXAMPLE_CHECK(fx_media_extended_space_available(&g_vol.media, &free_ext));
    EXAMPLE_ASSERT((ULONG64)free_initial == free_ext);
    EXAMPLE_LOG_INFO(TAG, "initial free=%lu B (%lu clusters)", free_initial,
                     free_initial / FX_EX_SECTOR_SIZE);

    /* 写入 1024 B（恰好占用 2 个 512 B 簇）。 */
    memset(g_payload, 0x5Au, sizeof(g_payload));
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "SPACE.BIN"));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "SPACE.BIN", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_write(&g_file, g_payload, (ULONG)sizeof(g_payload)));
    EXAMPLE_CHECK(fx_file_close(&g_file));
    EXAMPLE_CHECK(fx_media_flush(&g_vol.media));

    EXAMPLE_CHECK(fx_media_space_available(&g_vol.media, &free_after_write));
    EXAMPLE_LOG_INFO(TAG, "after write 1024 B: free=%lu B (delta=%lu B)", free_after_write,
                     free_initial - free_after_write);
    EXAMPLE_ASSERT(free_initial - free_after_write == (ULONG)sizeof(g_payload));

    /* 删除文件后应完全回收所占簇空间。 */
    EXAMPLE_CHECK(fx_file_delete(&g_vol.media, "SPACE.BIN"));
    EXAMPLE_CHECK(fx_media_flush(&g_vol.media));
    EXAMPLE_CHECK(fx_media_space_available(&g_vol.media, &free_after_delete));
    EXAMPLE_LOG_INFO(TAG, "after delete: free=%lu B", free_after_delete);
    EXAMPLE_ASSERT(free_after_delete == free_initial);

    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: FreeSpace accounting verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX 并创建剩余空间演示线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    return tx_thread_create(&g_worker_thread, "fx_space", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
