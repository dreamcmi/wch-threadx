/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX 文件定位示例：演示绝对定位 fx_file_seek() 与相对定位 fx_file_relative_seek()
 * 及随机覆写。
 */
#include "fx_example_common.h"

#define TAG "FX_SEEK"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];
static FX_EX_RAM_VOLUME g_vol;
static FX_FILE g_file;
static CHAR g_buf[64];

/** @brief 工作线程入口：写入 26 个字母，通过四种定位模式读写并局部覆写后校验整文件。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    static const CHAR k_alpha[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    static const CHAR k_patch[] = "1234";
    ULONG actual = 0u;

    EXAMPLE_CHECK(fx_ex_ram_volume_format_and_open(&g_vol, "WCH_SEEK"));
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "ALPHA.TXT"));

    /* 1. 写入 26 字节初始内容，并使用绝对 seek 到偏移 10 处覆写 4 字节（KLMN -> 1234）。 */
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "ALPHA.TXT", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_write(&g_file, (VOID *)(uintptr_t)k_alpha, 26u));
    EXAMPLE_CHECK(fx_file_seek(&g_file, 10u));
    EXAMPLE_CHECK(fx_file_write(&g_file, (VOID *)(uintptr_t)k_patch, 4u));
    EXAMPLE_CHECK(fx_file_close(&g_file));

    /* 2. 以读模式打开，依次验证绝对定位与全部 4 种相对定位方向。 */
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "ALPHA.TXT", FX_OPEN_FOR_READ));

    /* FX_SEEK_BEGIN + 10 -> 应读出 "1234" */
    memset(g_buf, 0, sizeof(g_buf));
    EXAMPLE_CHECK(fx_file_relative_seek(&g_file, 10u, FX_SEEK_BEGIN));
    EXAMPLE_CHECK(fx_file_read(&g_file, g_buf, 4u, &actual));
    EXAMPLE_ASSERT(actual == 4u && memcmp(g_buf, "1234", 4u) == 0);
    EXAMPLE_LOG_INFO(TAG, "SEEK_BEGIN+10 -> '%s'", g_buf);

    /* 当前位置 14，FX_SEEK_FORWARD + 2 -> 位置 16，应读出 "QRST" */
    memset(g_buf, 0, sizeof(g_buf));
    EXAMPLE_CHECK(fx_file_relative_seek(&g_file, 2u, FX_SEEK_FORWARD));
    EXAMPLE_CHECK(fx_file_read(&g_file, g_buf, 4u, &actual));
    EXAMPLE_ASSERT(actual == 4u && memcmp(g_buf, "QRST", 4u) == 0);
    EXAMPLE_LOG_INFO(TAG, "SEEK_FORWARD+2 -> '%s'", g_buf);

    /* 当前位置 20，FX_SEEK_BACK + 12 -> 位置 8，应读出 "IJ12" */
    memset(g_buf, 0, sizeof(g_buf));
    EXAMPLE_CHECK(fx_file_relative_seek(&g_file, 12u, FX_SEEK_BACK));
    EXAMPLE_CHECK(fx_file_read(&g_file, g_buf, 4u, &actual));
    EXAMPLE_ASSERT(actual == 4u && memcmp(g_buf, "IJ12", 4u) == 0);
    EXAMPLE_LOG_INFO(TAG, "SEEK_BACK+12 -> '%s'", g_buf);

    /* FX_SEEK_END + 4 -> 从文件尾倒退 4 字节（位置 22），应读出 "WXYZ" */
    memset(g_buf, 0, sizeof(g_buf));
    EXAMPLE_CHECK(fx_file_relative_seek(&g_file, 4u, FX_SEEK_END));
    EXAMPLE_CHECK(fx_file_read(&g_file, g_buf, 4u, &actual));
    EXAMPLE_ASSERT(actual == 4u && memcmp(g_buf, "WXYZ", 4u) == 0);
    EXAMPLE_LOG_INFO(TAG, "SEEK_END+4 -> '%s'", g_buf);

    /* 回到起点校验完整文件。 */
    memset(g_buf, 0, sizeof(g_buf));
    EXAMPLE_CHECK(fx_file_seek(&g_file, 0u));
    EXAMPLE_CHECK(fx_file_read(&g_file, g_buf, 26u, &actual));
    EXAMPLE_ASSERT(actual == 26u);
    EXAMPLE_ASSERT(memcmp(g_buf, "ABCDEFGHIJ1234OPQRSTUVWXYZ", 26u) == 0);
    EXAMPLE_CHECK(fx_file_close(&g_file));

    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: Seek & relative seek verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX 并创建定位示例线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    return tx_thread_create(&g_worker_thread, "fx_seek", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
