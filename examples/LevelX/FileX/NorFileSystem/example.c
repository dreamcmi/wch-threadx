/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX + LevelX NOR 联合文件系统示例，支持 H417、V307RC 真实 NOR 与通用 RAM 模拟 NOR。
 * @details 关闭两层后重新挂载，独立验证原有文件的长度和完整内容。
 */
#include "fx_example_common.h"
#include "lx_example_common.h"

#ifdef WCH_LEVELX_HW
#include "fx_wch_nor.h"
#include "storage.h"
#endif

#define TAG "LX_FX_NOR"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];
static FX_FILE g_file;
static CHAR g_read_buf[128];
static const CHAR k_content[] = "Eclipse FileX + LevelX NOR unified stack verified!";

#ifdef WCH_LEVELX_HW
static WCH_NOR_VOLUME g_hw_vol;
static _Alignas(4) UCHAR g_hw_cache[2u * WCH_NOR_SECTOR_BYTES];
#else
static FX_EX_LX_NOR_VOLUME g_sim_vol;
#endif

/** @brief 读回已打开的文件，长度和每个字节均须与示例载荷一致。 */
static void verify_open_file(const char *label)
{
    ULONG actual = 0u;
    memset(g_read_buf, 0, sizeof(g_read_buf));
    EXAMPLE_CHECK(fx_file_read(&g_file, g_read_buf, (ULONG)(sizeof(g_read_buf) - 1u), &actual));
    EXAMPLE_CHECK(fx_file_close(&g_file));
    EXAMPLE_ASSERT(actual == sizeof(k_content) - 1u && memcmp(g_read_buf, k_content, actual) == 0);
    EXAMPLE_LOG_INFO(TAG, "[%s] verified LX_NOR.TXT (%lu B): '%s'", label, actual, g_read_buf);
}

/** @brief 只读验证重挂载后的文件，禁止重新创建或写入。 */
static void verify_remount(FX_MEDIA *media)
{
    EXAMPLE_CHECK(fx_file_open(media, &g_file, "LX_NOR.TXT", FX_OPEN_FOR_READ));
    verify_open_file("remount");
}

/** @brief 仅创建新文件或更新已验证的本例文件，避免覆盖同名的其他内容。 */
static void run_filesystem_checks(FX_MEDIA *media, const char *mode_label)
{
    const ULONG len = (ULONG)(sizeof(k_content) - 1u);
    ULONG free_bytes = 0u;

    EXAMPLE_CHECK(fx_media_space_available(media, &free_bytes));
    EXAMPLE_LOG_INFO(TAG, "[%s] mounted FAT12, free=%lu B", mode_label, free_bytes);

    UINT st = fx_file_open(media, &g_file, "LX_NOR.TXT", FX_OPEN_FOR_READ);
    if (st == FX_SUCCESS)
    {
        verify_open_file("existing");
    }
    else
    {
        EXAMPLE_CHECK_STATUS(st, FX_NOT_FOUND);
        EXAMPLE_CHECK(fx_file_create(media, "LX_NOR.TXT"));
    }

    EXAMPLE_CHECK(fx_file_open(media, &g_file, "LX_NOR.TXT", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_seek(&g_file, 0u));
    EXAMPLE_CHECK(fx_file_write(&g_file, (VOID *)(uintptr_t)k_content, len));
    EXAMPLE_CHECK(fx_file_close(&g_file));
    EXAMPLE_CHECK(fx_media_flush(media));

    EXAMPLE_CHECK(fx_file_open(media, &g_file, "LX_NOR.TXT", FX_OPEN_FOR_READ));
    verify_open_file(mode_label);
}

/** @brief 工作线程入口：按构建模式挂载真实 WCH NOR 或 RAM 模拟 NOR，完成 FileX 读写与重挂载验证。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

#ifdef WCH_LEVELX_HW
    memset(&g_hw_vol, 0, sizeof(g_hw_vol));
    EXAMPLE_CHECK(wch_nor_mount(&g_hw_vol, &wch_board_nor, g_hw_cache, (ULONG)sizeof(g_hw_cache)));
    run_filesystem_checks(&g_hw_vol.media, "HW_NOR");
    EXAMPLE_CHECK(wch_nor_unmount(&g_hw_vol));
    EXAMPLE_CHECK(wch_nor_mount(&g_hw_vol, &wch_board_nor, g_hw_cache, (ULONG)sizeof(g_hw_cache)));
    verify_remount(&g_hw_vol.media);
    EXAMPLE_CHECK(wch_nor_unmount(&g_hw_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: FileX + LevelX HW NOR verified");
#else
    memset(&g_sim_vol, 0, sizeof(g_sim_vol));
    lx_ex_nor_sim_reset(&g_sim_vol.sim);

    /* 1. 打开 LevelX RAM NOR 并在其上格式化/打开 FileX FAT12 卷。 */
    EXAMPLE_CHECK(lx_nor_flash_open_extended(&g_sim_vol.flash, "NOR_FS", lx_ex_nor_sim_driver_init,
                                             &g_sim_vol.sim));
    EXAMPLE_CHECK(fx_media_format(&g_sim_vol.media, fx_ex_lx_nor_sim_driver, &g_sim_vol,
                                  g_sim_vol.cache, (UINT)sizeof(g_sim_vol.cache), "LX_NOR", 1u, 16u,
                                  0u, LX_EX_NOR_LOGICAL_SECTORS, LX_EX_NOR_SECTOR_BYTES, 1u, 1u,
                                  1u));
    EXAMPLE_CHECK(fx_media_open(&g_sim_vol.media, "LX_NOR", fx_ex_lx_nor_sim_driver, &g_sim_vol,
                                g_sim_vol.cache, (ULONG)sizeof(g_sim_vol.cache)));

    run_filesystem_checks(&g_sim_vol.media, "RAM_SIM_NOR");

    /* 2. 先卸载 FileX 再关闭 LevelX，随后免格式化重新打开验证模拟 NOR 内数据持久存在。 */
    EXAMPLE_CHECK(fx_media_close(&g_sim_vol.media));
    EXAMPLE_CHECK(lx_nor_flash_close(&g_sim_vol.flash));

    EXAMPLE_CHECK(lx_nor_flash_open_extended(&g_sim_vol.flash, "NOR_FS", lx_ex_nor_sim_driver_init,
                                             &g_sim_vol.sim));
    EXAMPLE_CHECK(fx_media_open(&g_sim_vol.media, "LX_NOR", fx_ex_lx_nor_sim_driver, &g_sim_vol,
                                g_sim_vol.cache, (ULONG)sizeof(g_sim_vol.cache)));

    verify_remount(&g_sim_vol.media);
    EXAMPLE_LOG_INFO(TAG, "[RAM_SIM_NOR] remount OK, erases=%lu", g_sim_vol.sim.erase_calls);

    EXAMPLE_CHECK(fx_media_close(&g_sim_vol.media));
    EXAMPLE_CHECK(lx_nor_flash_close(&g_sim_vol.flash));
    EXAMPLE_LOG_INFO(TAG, "PASS: FileX + LevelX RAM NOR verified");
#endif

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX、LevelX NOR 并创建联合文件系统线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();
    lx_nor_flash_initialize();

    return tx_thread_create(&g_worker_thread, "lx_fx_nor", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), LX_EX_THREAD_PRIO, LX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
