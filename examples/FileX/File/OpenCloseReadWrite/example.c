/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX 文件读写基础示例：演示打开、写入、关闭、读回、内容比对与 EOF 检测。
 */
#include "fx_example_common.h"

#define TAG "FX_RW"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];
static FX_EX_RAM_VOLUME g_vol;
static FX_FILE g_file;
static CHAR g_read_buf[128];

/** @brief 工作线程入口：写入文本消息并完整读回逐字节校验，随后验证 EOF 返回码。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    static const CHAR k_message[] = "Hello Eclipse FileX on WCH QingKe RISC-V!";
    const ULONG msg_len = (ULONG)(sizeof(k_message) - 1u);
    ULONG actual = 0u;

    EXAMPLE_CHECK(fx_ex_ram_volume_format_and_open(&g_vol, "WCH_RW"));

    /* 1. 创建并以写模式打开文件，写入字符串数据。 */
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "HELLO.TXT"));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "HELLO.TXT", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_write(&g_file, (VOID *)(uintptr_t)k_message, msg_len));
    EXAMPLE_CHECK(fx_file_close(&g_file));
    EXAMPLE_CHECK(fx_media_flush(&g_vol.media));
    EXAMPLE_LOG_INFO(TAG, "wrote %lu bytes to HELLO.TXT", msg_len);

    /* 2. 以只读模式重新打开，完整读回并比对。 */
    memset(g_read_buf, 0, sizeof(g_read_buf));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "HELLO.TXT", FX_OPEN_FOR_READ));
    EXAMPLE_CHECK(fx_file_read(&g_file, g_read_buf, (ULONG)(sizeof(g_read_buf) - 1u), &actual));
    EXAMPLE_ASSERT(actual == msg_len);
    EXAMPLE_ASSERT(memcmp(g_read_buf, k_message, msg_len) == 0);
    EXAMPLE_LOG_INFO(TAG, "read %lu bytes: '%s'", actual, g_read_buf);

    /* 3. 文件指针已位于末尾，再次读取应返回 FX_END_OF_FILE。 */
    EXAMPLE_CHECK_STATUS(fx_file_read(&g_file, g_read_buf, 16u, &actual), FX_END_OF_FILE);
    EXAMPLE_ASSERT(actual == 0u);
    EXAMPLE_CHECK(fx_file_close(&g_file));

    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: OpenCloseReadWrite verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX 并创建读写演示线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    return tx_thread_create(&g_worker_thread, "fx_rw", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
