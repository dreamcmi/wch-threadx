/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX 目录遍历与文件搜索示例：遍历目录项并输出属性、大小、时间戳及按后缀筛选。
 */
#include "fx_example_common.h"

#define TAG "FX_TRAVERSE"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];
static FX_EX_RAM_VOLUME g_vol;
static FX_FILE g_file;
static CHAR g_entry_name[FX_MAX_LONG_NAME_LEN];

/** @brief 大小写不敏感检查字符串是否以指定后缀结尾（用于文件搜索过滤）。 */
static UINT ends_with_ci(const CHAR *name, const CHAR *suffix)
{
    size_t nlen = strlen(name);
    size_t slen = strlen(suffix);
    if (nlen < slen)
    {
        return 0u;
    }
    const CHAR *tail = name + (nlen - slen);
    for (size_t i = 0u; i < slen; ++i)
    {
        CHAR a = tail[i];
        CHAR b = suffix[i];
        if (a >= 'a' && a <= 'z')
        {
            a = (CHAR)(a - ('a' - 'A'));
        }
        if (b >= 'a' && b <= 'z')
        {
            b = (CHAR)(b - ('a' - 'A'));
        }
        if (a != b)
        {
            return 0u;
        }
    }
    return 1u;
}

/** @brief 创建演示文件并写入指定字节数。 */
static void create_sample_file(CHAR *path, ULONG bytes)
{
    UCHAR buf[64];
    memset(buf, 0xA5u, sizeof(buf));
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, path));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, path, FX_OPEN_FOR_WRITE));
    while (bytes > 0u)
    {
        ULONG step = (bytes > sizeof(buf)) ? (ULONG)sizeof(buf) : bytes;
        EXAMPLE_CHECK(fx_file_write(&g_file, buf, step));
        bytes -= step;
    }
    EXAMPLE_CHECK(fx_file_close(&g_file));
}

/** @brief 工作线程入口：构建测试目录树，使用 full_entry_find 遍历并统计目录、文件及 .BIN 匹配项。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_CHECK(fx_ex_ram_volume_format_and_open(&g_vol, "WCH_SCAN"));
    EXAMPLE_CHECK(fx_system_date_set(2026u, 5u, 1u));
    EXAMPLE_CHECK(fx_system_time_set(10u, 20u, 30u));

    /* 1. 准备测试目录 /SCAN 及其中的子目录和多种文件。 */
    EXAMPLE_CHECK(fx_directory_create(&g_vol.media, "/SCAN"));
    EXAMPLE_CHECK(fx_directory_create(&g_vol.media, "/SCAN/SUBDIR"));
    create_sample_file("/SCAN/BOOT.BIN", 128u);
    create_sample_file("/SCAN/README.TXT", 42u);
    create_sample_file("/SCAN/sensor_firmware_v2.bin", 256u);

    /* 2. 切换至 /SCAN 并依次遍历所有目录项。 */
    EXAMPLE_CHECK(fx_directory_default_set(&g_vol.media, "/SCAN"));

    UINT attrs = 0u;
    ULONG size = 0u;
    UINT year = 0u;
    UINT month = 0u;
    UINT day = 0u;
    UINT hour = 0u;
    UINT minute = 0u;
    UINT second = 0u;

    ULONG dir_count = 0u;
    ULONG file_count = 0u;
    ULONG bin_matches = 0u;

    UINT status = fx_directory_first_full_entry_find(&g_vol.media, g_entry_name, &attrs, &size,
                                                     &year, &month, &day, &hour, &minute, &second);
    while (status == FX_SUCCESS)
    {
        /* 跳过子目录中的 "." 和 ".." 特殊项。 */
        if (strcmp(g_entry_name, ".") != 0 && strcmp(g_entry_name, "..") != 0)
        {
            if ((attrs & FX_DIRECTORY) != 0u)
            {
                ++dir_count;
                EXAMPLE_LOG_INFO(TAG, "  [DIR ] %s (%04u-%02u-%02u)", g_entry_name, year, month,
                                 day);
            }
            else if ((attrs & FX_VOLUME) == 0u)
            {
                ++file_count;
                UINT is_bin = ends_with_ci(g_entry_name, ".BIN");
                if (is_bin != 0u)
                {
                    ++bin_matches;
                }
                EXAMPLE_LOG_INFO(TAG, "  [FILE] %s size=%lu %04u-%02u-%02u %02u:%02u:%02u%s",
                                 g_entry_name, size, year, month, day, hour, minute, second,
                                 is_bin ? " [MATCH .BIN]" : "");
            }
        }
        status = fx_directory_next_full_entry_find(&g_vol.media, g_entry_name, &attrs, &size, &year,
                                                   &month, &day, &hour, &minute, &second);
    }
    EXAMPLE_CHECK_STATUS(status, FX_NO_MORE_ENTRIES);

    EXAMPLE_ASSERT(dir_count == 1u);
    EXAMPLE_ASSERT(file_count == 3u);
    EXAMPLE_ASSERT(bin_matches == 2u);
    EXAMPLE_LOG_INFO(TAG, "summary: dirs=%lu files=%lu bin_matches=%lu", dir_count, file_count,
                     bin_matches);

    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: TraverseSearch verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX 并创建目录遍历示例线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    return tx_thread_create(&g_worker_thread, "fx_scan", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
