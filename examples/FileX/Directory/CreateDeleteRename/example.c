/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX 目录创建、重命名与删除示例：演示多级目录管理及非空目录删除保护。
 */
#include "fx_example_common.h"

#define TAG "FX_DIR_CRUD"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];
static FX_EX_RAM_VOLUME g_vol;

/** @brief 工作线程入口：创建多级目录，验证非空目录禁止删除、目录重命名及清空后逐级删除。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_CHECK(fx_ex_ram_volume_format_and_open(&g_vol, "WCH_DIR"));

    /* 1. 创建两级目录 /LOGS 与 /LOGS/2026，并用 fx_directory_name_test() 校验存在。 */
    EXAMPLE_CHECK(fx_directory_create(&g_vol.media, "/LOGS"));
    EXAMPLE_CHECK(fx_directory_create(&g_vol.media, "/LOGS/2026"));
    EXAMPLE_CHECK(fx_directory_name_test(&g_vol.media, "/LOGS/2026"));
    EXAMPLE_LOG_INFO(TAG, "created /LOGS/2026");

    /* 2. 在子目录内创建文件，验证删除非空目录返回 FX_DIR_NOT_EMPTY。 */
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "/LOGS/2026/TEMP.TXT"));
    EXAMPLE_CHECK_STATUS(fx_directory_delete(&g_vol.media, "/LOGS/2026"), FX_DIR_NOT_EMPTY);
    EXAMPLE_LOG_INFO(TAG, "non-empty delete rejected with FX_DIR_NOT_EMPTY");

    /* 3. 重命名子目录 /LOGS/2026 -> /LOGS/ARCH，其内部文件随目录保留。 */
    EXAMPLE_CHECK(fx_directory_rename(&g_vol.media, "/LOGS/2026", "/LOGS/ARCH"));
    EXAMPLE_CHECK_STATUS(fx_directory_name_test(&g_vol.media, "/LOGS/2026"), FX_NOT_FOUND);
    EXAMPLE_CHECK(fx_directory_name_test(&g_vol.media, "/LOGS/ARCH"));
    EXAMPLE_LOG_INFO(TAG, "renamed /LOGS/2026 -> /LOGS/ARCH");

    /* 4. 先删除内部文件，再依次删除空的子目录与父目录。 */
    EXAMPLE_CHECK(fx_file_delete(&g_vol.media, "/LOGS/ARCH/TEMP.TXT"));
    EXAMPLE_CHECK(fx_directory_delete(&g_vol.media, "/LOGS/ARCH"));
    EXAMPLE_CHECK(fx_directory_delete(&g_vol.media, "/LOGS"));
    EXAMPLE_CHECK_STATUS(fx_directory_name_test(&g_vol.media, "/LOGS"), FX_NOT_FOUND);

    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: Directory CreateDeleteRename verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX 并创建目录管理示例线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    return tx_thread_create(&g_worker_thread, "fx_dir", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
