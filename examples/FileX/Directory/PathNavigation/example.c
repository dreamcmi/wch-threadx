/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX 目录导航示例：演示全局默认目录与线程局部路径（FX_LOCAL_PATH）隔离机制。
 */
#include "fx_example_common.h"

#define TAG "FX_PATH"

#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 24)
#define PATH_HELPER_STACK 1024u
#else
#define PATH_HELPER_STACK 1280u
#endif

static TX_THREAD g_main_thread;
static TX_THREAD g_helper_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_main_stack[FX_EX_STACK_SIZE];
static EXAMPLE_STACK_ALIGN UCHAR g_helper_stack[PATH_HELPER_STACK];
static TX_SEMAPHORE g_helper_done;

static FX_EX_RAM_VOLUME g_vol;
/* FX_LOCAL_PATH 约占 640 B，须静态分配并绑定到使用它的线程。 */
static FX_LOCAL_PATH g_helper_local_path;
static CHAR g_path_buf[64];

/** @brief 用绝对路径核对新建的普通文件，调用时 RAM 卷必须保持打开。
 *  @param path 待检查文件的绝对路径。
 */
static void verify_empty_file(CHAR *path)
{
    UINT attributes = 0u;
    ULONG size = 0u;

    /* FileX 要求至少传入一个输出指针，全部为空会返回 FX_PTR_ERROR。 */
    EXAMPLE_CHECK(fx_directory_information_get(&g_vol.media, path, &attributes, &size, FX_NULL,
                                               FX_NULL, FX_NULL, FX_NULL, FX_NULL, FX_NULL));
    EXAMPLE_ASSERT((attributes & (FX_DIRECTORY | FX_VOLUME)) == 0u);
    EXAMPLE_ASSERT(size == 0u);
}

/** @brief 辅助线程入口：为本线程绑定独立局部路径 /DATA，创建相对路径文件不影响全局默认目录。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void helper_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    CHAR local_copy[64];

    /* 设置线程局部路径为 /DATA（覆盖本线程对全局默认路径 /CFG 的继承）。 */
    EXAMPLE_CHECK(fx_directory_local_path_set(&g_vol.media, &g_helper_local_path, "/DATA"));
    memset(local_copy, 0, sizeof(local_copy));
    EXAMPLE_CHECK(
        fx_directory_local_path_get_copy(&g_vol.media, local_copy, (UINT)sizeof(local_copy)));
    EXAMPLE_ASSERT(strcmp(local_copy, "/DATA") == 0);
    EXAMPLE_LOG_INFO(TAG, "helper local path='%s'", local_copy);

    /* 使用相对文件名创建文件 -> 实际落入 /DATA/ITEM.TXT。 */
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "ITEM.TXT"));

    /* 退出前清除本线程局部路径。 */
    EXAMPLE_CHECK(fx_directory_local_path_clear(&g_vol.media));
    EXAMPLE_CHECK(tx_semaphore_put(&g_helper_done));
}

/** @brief 主线程入口：设置全局默认目录 /CFG，启动辅助线程并验证两路径互不干扰。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void main_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_CHECK(fx_ex_ram_volume_format_and_open(&g_vol, "WCH_PATH"));
    EXAMPLE_CHECK(fx_directory_create(&g_vol.media, "/CFG"));
    EXAMPLE_CHECK(fx_directory_create(&g_vol.media, "/DATA"));

    /* 1. 设置介质全局默认目录为 /CFG 并查询校验。 */
    EXAMPLE_CHECK(fx_directory_default_set(&g_vol.media, "/CFG"));
    memset(g_path_buf, 0, sizeof(g_path_buf));
    EXAMPLE_CHECK(
        fx_directory_default_get_copy(&g_vol.media, g_path_buf, (UINT)sizeof(g_path_buf)));
    EXAMPLE_ASSERT(strcmp(g_path_buf, "/CFG") == 0);
    EXAMPLE_LOG_INFO(TAG, "global default path='%s'", g_path_buf);

    /* 2. 启动辅助线程，使其在独立局部路径 /DATA 下创建相对文件 ITEM.TXT。 */
    EXAMPLE_CHECK(tx_thread_resume(&g_helper_thread));
    EXAMPLE_CHECK(tx_semaphore_get(&g_helper_done, example_ms_to_ticks(5000u)));

    /* 3. 主线程未设置局部路径，仍沿用全局默认目录 /CFG，创建同名相对文件 ITEM.TXT。 */
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "ITEM.TXT"));

    /* 4. 切回根目录，用绝对路径确认 /CFG/ITEM.TXT 与 /DATA/ITEM.TXT 均独立存在。 */
    EXAMPLE_CHECK(fx_directory_default_set(&g_vol.media, "/"));
    verify_empty_file("/CFG/ITEM.TXT");
    verify_empty_file("/DATA/ITEM.TXT");
    EXAMPLE_LOG_INFO(TAG, "verified isolated /CFG/ITEM.TXT and /DATA/ITEM.TXT");

    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: PathNavigation verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX、同步信号量以及主/辅导航线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    UINT status = tx_semaphore_create(&g_helper_done, "fx_path_sem", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    status = tx_thread_create(&g_main_thread, "fx_path_main", main_thread_entry, 0u, g_main_stack,
                              sizeof(g_main_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                              TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    return tx_thread_create(&g_helper_thread, "fx_path_hlp", helper_thread_entry, 0u,
                            g_helper_stack, sizeof(g_helper_stack), FX_EX_THREAD_PRIO + 1u,
                            FX_EX_THREAD_PRIO + 1u, TX_NO_TIME_SLICE, TX_DONT_START);
}
