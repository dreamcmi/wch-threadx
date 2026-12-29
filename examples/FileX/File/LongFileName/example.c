/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX 长文件名（LFN）示例：演示长文件名创建、读写以及长名与 8.3 短名双向转换。
 */
#include "fx_example_common.h"

#define TAG "FX_LFN"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];
static FX_EX_RAM_VOLUME g_vol;
static FX_FILE g_file;
static CHAR g_short_name[FX_MAX_SHORT_NAME_LEN];
static CHAR g_long_name[FX_MAX_LONG_NAME_LEN];
static CHAR g_read_buf[64];

/** @brief 工作线程入口：创建长文件名并写入数据，验证长/短名互相转换并通过 8.3 短名成功读回。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    static const CHAR k_lfn[] = "wch_threadx_sensor_calibration_2026.log";
    static const CHAR k_data[] = "gain=1.024,offset=-3";
    const ULONG data_len = (ULONG)(sizeof(k_data) - 1u);
    ULONG actual = 0u;

    EXAMPLE_CHECK(fx_ex_ram_volume_format_and_open(&g_vol, "WCH_LFN"));

    /* 1. 创建超过 8.3 限制的长文件名并写入数据。 */
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, (CHAR *)(uintptr_t)k_lfn));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, (CHAR *)(uintptr_t)k_lfn, FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_write(&g_file, (VOID *)(uintptr_t)k_data, data_len));
    EXAMPLE_CHECK(fx_file_close(&g_file));
    EXAMPLE_LOG_INFO(TAG, "created LFN: '%s'", k_lfn);

    /* 2. 查询自动生成的 8.3 短文件名。 */
    memset(g_short_name, 0, sizeof(g_short_name));
    EXAMPLE_CHECK(fx_directory_short_name_get_extended(&g_vol.media, (CHAR *)(uintptr_t)k_lfn,
                                                       g_short_name, (UINT)sizeof(g_short_name)));
    EXAMPLE_ASSERT(g_short_name[0] != '\0');
    EXAMPLE_LOG_INFO(TAG, "short 8.3 alias: '%s'", g_short_name);

    /* 3. 由 8.3 短文件名反查还原长文件名并校验完全一致。 */
    memset(g_long_name, 0, sizeof(g_long_name));
    EXAMPLE_CHECK(fx_directory_long_name_get_extended(&g_vol.media, g_short_name, g_long_name,
                                                      (UINT)sizeof(g_long_name)));
    EXAMPLE_LOG_INFO(TAG, "resolved back LFN: '%s'", g_long_name);
    EXAMPLE_ASSERT(strcmp(g_long_name, k_lfn) == 0);

    /* 4. 使用 8.3 短文件名直接打开并读取，确认指向同一份数据。 */
    memset(g_read_buf, 0, sizeof(g_read_buf));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, g_short_name, FX_OPEN_FOR_READ));
    EXAMPLE_CHECK(fx_file_read(&g_file, g_read_buf, (ULONG)(sizeof(g_read_buf) - 1u), &actual));
    EXAMPLE_CHECK(fx_file_close(&g_file));
    EXAMPLE_ASSERT(actual == data_len && memcmp(g_read_buf, k_data, data_len) == 0);
    EXAMPLE_LOG_INFO(TAG, "read via short name: '%s'", g_read_buf);

    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: LongFileName verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX 并创建长文件名示例线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    return tx_thread_create(&g_worker_thread, "fx_lfn", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
