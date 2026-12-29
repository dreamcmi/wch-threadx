/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX 文件创建与删除示例：演示创建、重复创建报错校验、存在性查询与删除校验。
 */
#include "fx_example_common.h"

#define TAG "FX_CREATE_DEL"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];
static FX_EX_RAM_VOLUME g_vol;
static FX_FILE g_file;

/** @brief 工作线程入口：演示创建、重复创建返回 FX_ALREADY_CREATED、删除及重复删除返回
 * FX_NOT_FOUND。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    UINT attrs = 0u;
    ULONG size = 0u;

    EXAMPLE_CHECK(fx_ex_ram_volume_format_and_open(&g_vol, "WCH_CRDEL"));

    /* 1. 创建新文件。 */
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "REPORT.TXT"));
    EXAMPLE_LOG_INFO(TAG, "created REPORT.TXT");

    /* 2. 再次创建同名文件应返回 FX_ALREADY_CREATED。 */
    EXAMPLE_CHECK_STATUS(fx_file_create(&g_vol.media, "REPORT.TXT"), FX_ALREADY_CREATED);
    EXAMPLE_LOG_INFO(TAG, "duplicate create returned FX_ALREADY_CREATED as expected");

    /* 3. 通过目录信息确认文件存在且初始长度为 0。 */
    EXAMPLE_CHECK(fx_directory_information_get(&g_vol.media, "REPORT.TXT", &attrs, &size, FX_NULL,
                                               FX_NULL, FX_NULL, FX_NULL, FX_NULL, FX_NULL));
    EXAMPLE_ASSERT(size == 0u);
    EXAMPLE_LOG_INFO(TAG, "verified entry: attr=0x%02x size=%lu", attrs, size);

    /* 4. 删除文件后，再次删除或打开均应返回 FX_NOT_FOUND。 */
    EXAMPLE_CHECK(fx_file_delete(&g_vol.media, "REPORT.TXT"));
    EXAMPLE_CHECK_STATUS(fx_file_delete(&g_vol.media, "REPORT.TXT"), FX_NOT_FOUND);
    EXAMPLE_CHECK_STATUS(fx_file_open(&g_vol.media, &g_file, "REPORT.TXT", FX_OPEN_FOR_READ),
                         FX_NOT_FOUND);
    EXAMPLE_LOG_INFO(TAG, "deleted REPORT.TXT and verified FX_NOT_FOUND");

    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: CreateDelete verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX 并创建工作线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    return tx_thread_create(&g_worker_thread, "fx_crdel", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
