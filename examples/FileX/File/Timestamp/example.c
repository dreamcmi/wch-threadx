/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX 时间戳示例：演示系统日期时间设置、创建文件自动打标与指定文件时间戳覆盖。
 */
#include "fx_example_common.h"

#define TAG "FX_TIME"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];
static FX_EX_RAM_VOLUME g_vol;

/** @brief 工作线程入口：设置 FileX 系统时钟、验证新文件时间戳并显式更新文件时间戳。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    UINT year = 0u;
    UINT month = 0u;
    UINT day = 0u;
    UINT hour = 0u;
    UINT minute = 0u;
    UINT second = 0u;

    EXAMPLE_CHECK(fx_ex_ram_volume_format_and_open(&g_vol, "WCH_TIME"));

    /* 1. 设置 FileX 系统时钟（FAT 时间精度为 2 秒，故使用偶数秒便于精确比对）。 */
    EXAMPLE_CHECK(fx_system_date_set(2026u, 3u, 15u));
    EXAMPLE_CHECK(fx_system_time_set(14u, 30u, 20u));
    EXAMPLE_CHECK(fx_system_date_get(&year, &month, &day));
    EXAMPLE_CHECK(fx_system_time_get(&hour, &minute, &second));
    EXAMPLE_LOG_INFO(TAG, "system clock=%04u-%02u-%02u %02u:%02u:%02u", year, month, day, hour,
                     minute, second);
    EXAMPLE_ASSERT(year == 2026u && month == 3u && day == 15u);

    /* 2. 创建文件时自动继承当前 FileX 系统日期与时间。 */
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "STAMP.TXT"));
    EXAMPLE_CHECK(fx_directory_information_get(&g_vol.media, "STAMP.TXT", FX_NULL, FX_NULL, &year,
                                               &month, &day, &hour, &minute, &second));
    EXAMPLE_LOG_INFO(TAG, "auto stamp=%04u-%02u-%02u %02u:%02u:%02u", year, month, day, hour,
                     minute, second);
    EXAMPLE_ASSERT(year == 2026u && month == 3u && day == 15u);
    EXAMPLE_ASSERT(hour == 14u && minute == 30u);

    /* 3. 使用 fx_file_date_time_set() 显式修改文件修改时间戳并回读验证。 */
    EXAMPLE_CHECK(fx_file_date_time_set(&g_vol.media, "STAMP.TXT", 2026u, 12u, 28u, 9u, 45u, 36u));
    EXAMPLE_CHECK(fx_directory_information_get(&g_vol.media, "STAMP.TXT", FX_NULL, FX_NULL, &year,
                                               &month, &day, &hour, &minute, &second));
    EXAMPLE_LOG_INFO(TAG, "custom stamp=%04u-%02u-%02u %02u:%02u:%02u", year, month, day, hour,
                     minute, second);
    EXAMPLE_ASSERT(year == 2026u && month == 12u && day == 28u);
    EXAMPLE_ASSERT(hour == 9u && minute == 45u && second == 36u);

    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: Timestamp verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX 并创建时间戳示例线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    return tx_thread_create(&g_worker_thread, "fx_time", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
