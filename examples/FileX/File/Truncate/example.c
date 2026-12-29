/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX 文件截断示例：对比 fx_file_truncate()（保留簇）与
 * fx_file_truncate_release()（释放尾簇）。
 */
#include "fx_example_common.h"

#define TAG "FX_TRUNCATE"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];
static FX_EX_RAM_VOLUME g_vol;
static FX_FILE g_file;
static UCHAR g_buf[512];

/** @brief 工作线程入口：写入 4 簇数据（2048 B），先仅逻辑截断、再截断并释放簇，核对剩余空间差异。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG free_empty = 0u;
    ULONG free_full = 0u;
    ULONG free_trunc_keep = 0u;
    ULONG free_trunc_release = 0u;
    ULONG actual = 0u;

    EXAMPLE_CHECK(fx_ex_ram_volume_format_and_open(&g_vol, "WCH_TRUNC"));
    EXAMPLE_CHECK(fx_media_space_available(&g_vol.media, &free_empty));

    /* 1. 创建文件并写入 4 个扇区（2048 B = 4 簇），每扇区填充可辨识模式。 */
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "BLOB.BIN"));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "BLOB.BIN", FX_OPEN_FOR_WRITE));
    for (UINT sec = 0u; sec < 4u; ++sec)
    {
        memset(g_buf, (int)(0x30u + sec), sizeof(g_buf));
        EXAMPLE_CHECK(fx_file_write(&g_file, g_buf, (ULONG)sizeof(g_buf)));
    }
    EXAMPLE_CHECK(fx_media_space_available(&g_vol.media, &free_full));
    EXAMPLE_LOG_INFO(TAG, "wrote 2048 B: size=%lu free=%lu (used=%lu)",
                     (ULONG)g_file.fx_file_current_file_size, free_full, free_empty - free_full);
    EXAMPLE_ASSERT(free_empty - free_full == 2048u);

    /* 2. 调用 fx_file_truncate() 将逻辑大小截断至 600 B（跨 2 簇），但保留已分配的 4 簇。 */
    EXAMPLE_CHECK(fx_file_truncate(&g_file, 600u));
    EXAMPLE_CHECK(fx_media_space_available(&g_vol.media, &free_trunc_keep));
    EXAMPLE_LOG_INFO(TAG, "after truncate(600): size=%lu avail_alloc=%lu free=%lu",
                     (ULONG)g_file.fx_file_current_file_size,
                     (ULONG)g_file.fx_file_current_available_size, free_trunc_keep);
    EXAMPLE_ASSERT(g_file.fx_file_current_file_size == 600u);
    EXAMPLE_ASSERT(free_trunc_keep == free_full);

    /* 3. 调用 fx_file_truncate_release() 将大小截断至 300 B（仅需 1 簇）并归还多余 3 簇。 */
    EXAMPLE_CHECK(fx_file_truncate_release(&g_file, 300u));
    EXAMPLE_CHECK(fx_media_space_available(&g_vol.media, &free_trunc_release));
    EXAMPLE_LOG_INFO(TAG, "after truncate_release(300): size=%lu free=%lu (reclaimed=%lu B)",
                     (ULONG)g_file.fx_file_current_file_size, free_trunc_release,
                     free_trunc_release - free_trunc_keep);
    EXAMPLE_ASSERT(g_file.fx_file_current_file_size == 300u);
    EXAMPLE_ASSERT(free_trunc_release - free_trunc_keep == 1536u);
    EXAMPLE_CHECK(fx_file_close(&g_file));

    /* 4. 重新以读模式验证保留的前 300 字节内容（均为 0x30）。 */
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "BLOB.BIN", FX_OPEN_FOR_READ));
    EXAMPLE_CHECK(fx_file_read(&g_file, g_buf, (ULONG)sizeof(g_buf), &actual));
    EXAMPLE_ASSERT(actual == 300u);
    for (ULONG i = 0u; i < actual; ++i)
    {
        EXAMPLE_ASSERT(g_buf[i] == 0x30u);
    }
    EXAMPLE_CHECK(fx_file_close(&g_file));

    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: Truncate vs truncate_release verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX 并创建截断示例线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    return tx_thread_create(&g_worker_thread, "fx_trunc", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
