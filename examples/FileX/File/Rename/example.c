/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX 文件重命名示例：演示同目录改名、跨子目录移动以及旧路径失效与内容完整性校验。
 */
#include "fx_example_common.h"

#define TAG "FX_RENAME"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];
static FX_EX_RAM_VOLUME g_vol;
static FX_FILE g_file;
static CHAR g_read_buf[64];

/** @brief 工作线程入口：创建并写入文件，演示同目录改名与跨目录移动并校验数据一致。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    static const CHAR k_payload[] = "rename-persistence-payload-2026";
    const ULONG len = (ULONG)(sizeof(k_payload) - 1u);
    ULONG actual = 0u;

    EXAMPLE_CHECK(fx_ex_ram_volume_format_and_open(&g_vol, "WCH_RENAME"));

    /* 1. 创建原始文件并写入内容。 */
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "DRAFT.TXT"));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "DRAFT.TXT", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_write(&g_file, (VOID *)(uintptr_t)k_payload, len));
    EXAMPLE_CHECK(fx_file_close(&g_file));

    /* 2. 同目录重命名：DRAFT.TXT -> FINAL.TXT（重命名前须关闭文件）。 */
    EXAMPLE_CHECK(fx_file_rename(&g_vol.media, "DRAFT.TXT", "FINAL.TXT"));
    EXAMPLE_CHECK_STATUS(fx_file_open(&g_vol.media, &g_file, "DRAFT.TXT", FX_OPEN_FOR_READ),
                         FX_NOT_FOUND);
    EXAMPLE_LOG_INFO(TAG, "renamed DRAFT.TXT -> FINAL.TXT");

    /* 3. 创建子目录并将文件跨目录移动到 /ARCHIVE/SAVED.TXT。 */
    EXAMPLE_CHECK(fx_directory_create(&g_vol.media, "ARCHIVE"));
    EXAMPLE_CHECK(fx_file_rename(&g_vol.media, "FINAL.TXT", "/ARCHIVE/SAVED.TXT"));
    EXAMPLE_CHECK_STATUS(fx_file_open(&g_vol.media, &g_file, "FINAL.TXT", FX_OPEN_FOR_READ),
                         FX_NOT_FOUND);

    /* 4. 打开移动后的文件并验证内容未变化。 */
    memset(g_read_buf, 0, sizeof(g_read_buf));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "/ARCHIVE/SAVED.TXT", FX_OPEN_FOR_READ));
    EXAMPLE_CHECK(fx_file_read(&g_file, g_read_buf, (ULONG)(sizeof(g_read_buf) - 1u), &actual));
    EXAMPLE_CHECK(fx_file_close(&g_file));

    EXAMPLE_ASSERT(actual == len);
    EXAMPLE_ASSERT(memcmp(g_read_buf, k_payload, len) == 0);
    EXAMPLE_LOG_INFO(TAG, "moved to /ARCHIVE/SAVED.TXT, content='%s'", g_read_buf);

    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: Rename and move verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX 并创建重命名演示线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    return tx_thread_create(&g_worker_thread, "fx_rename", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
