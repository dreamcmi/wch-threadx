/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX 文件追加写入示例：演示 FX_OPEN_FOR_WRITE 默认将偏移定位到文件末尾的官方行为。
 */
#include "fx_example_common.h"

#define TAG "FX_APPEND"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];
static FX_EX_RAM_VOLUME g_vol;
static FX_FILE g_file;
static CHAR g_read_buf[128];

/** @brief 工作线程入口：分三次打开并追加写入，验证无需 seek 即可顺序拼接全部内容。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    static const CHAR k_part1[] = "line1:boot;";
    static const CHAR k_part2[] = "line2:sensor=25C;";
    static const CHAR k_part3[] = "line3:ok";
    static const CHAR k_expected[] = "line1:boot;line2:sensor=25C;line3:ok";
    ULONG actual = 0u;

    EXAMPLE_CHECK(fx_ex_ram_volume_format_and_open(&g_vol, "WCH_APPEND"));
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "APPEND.LOG"));

    /* 第 1 次写入：初始空文件。 */
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "APPEND.LOG", FX_OPEN_FOR_WRITE));
    EXAMPLE_ASSERT(g_file.fx_file_current_file_offset == 0u);
    EXAMPLE_CHECK(
        fx_file_write(&g_file, (VOID *)(uintptr_t)k_part1, (ULONG)(sizeof(k_part1) - 1u)));
    EXAMPLE_CHECK(fx_file_close(&g_file));

    /* 第 2 次以 FX_OPEN_FOR_WRITE 打开：FileX 自动将偏移定位至当前文件末尾，无需手动 seek。 */
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "APPEND.LOG", FX_OPEN_FOR_WRITE));
    EXAMPLE_LOG_INFO(TAG, "reopen #2 offset=%lu (auto at EOF)",
                     (ULONG)g_file.fx_file_current_file_offset);
    EXAMPLE_ASSERT(g_file.fx_file_current_file_offset == (ULONG64)(sizeof(k_part1) - 1u));
    EXAMPLE_CHECK(
        fx_file_write(&g_file, (VOID *)(uintptr_t)k_part2, (ULONG)(sizeof(k_part2) - 1u)));
    EXAMPLE_CHECK(fx_file_close(&g_file));

    /* 第 3 次追加写入。 */
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "APPEND.LOG", FX_OPEN_FOR_WRITE));
    EXAMPLE_LOG_INFO(TAG, "reopen #3 offset=%lu (auto at EOF)",
                     (ULONG)g_file.fx_file_current_file_offset);
    EXAMPLE_CHECK(
        fx_file_write(&g_file, (VOID *)(uintptr_t)k_part3, (ULONG)(sizeof(k_part3) - 1u)));
    EXAMPLE_CHECK(fx_file_close(&g_file));

    /* 读回全部拼接内容并校验。 */
    memset(g_read_buf, 0, sizeof(g_read_buf));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "APPEND.LOG", FX_OPEN_FOR_READ));
    EXAMPLE_CHECK(fx_file_read(&g_file, g_read_buf, (ULONG)(sizeof(g_read_buf) - 1u), &actual));
    EXAMPLE_CHECK(fx_file_close(&g_file));

    EXAMPLE_LOG_INFO(TAG, "combined (%lu B): '%s'", actual, g_read_buf);
    EXAMPLE_ASSERT(actual == (ULONG)(sizeof(k_expected) - 1u));
    EXAMPLE_ASSERT(memcmp(g_read_buf, k_expected, actual) == 0);

    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: Append semantics verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX 并创建追加写入示例线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    return tx_thread_create(&g_worker_thread, "fx_append", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
