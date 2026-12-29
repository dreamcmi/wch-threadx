/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX + LevelX NAND
 * 联合文件系统示例（软件模拟）：演示多文件读写、删除释放扇区与重挂载校验。
 */
#include "fx_example_common.h"
#include "lx_example_common.h"

#define TAG "LX_FX_NAND"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[LX_EX_STACK_SIZE];
static FX_EX_LX_NAND_VOLUME g_vol;
static FX_FILE g_file;
static CHAR g_read_buf[128];

/** @brief 工作线程入口：挂载 FileX+LevelX NAND，写入多文件、删除释放扇区、卸载后免格式化重开校验。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    static const CHAR k_cfg[] = "device=wch_node;nand_ftl=levelx;ecc=256b";
    static const CHAR k_tmp[] = "temporary-file-to-exercise-sector-release";
    const ULONG cfg_len = (ULONG)(sizeof(k_cfg) - 1u);
    const UINT root_entries = (LX_EX_NAND_BYTES_PER_PAGE <= 256u) ? 8u : 16u;
    ULONG actual = 0u;
    ULONG free_before_del = 0u;
    ULONG free_after_del = 0u;

    memset(&g_vol, 0, sizeof(g_vol));
    lx_ex_nand_sim_reset(&g_vol.sim);

    /* 1. 格式化并打开 LevelX NAND 模拟实例，在其之上建立 FileX FAT12 文件系统。 */
    EXAMPLE_CHECK(lx_nand_flash_format_extended(&g_vol.flash, "NAND_FS", lx_ex_nand_sim_driver_init,
                                                &g_vol.sim, g_vol.sim.work_mem,
                                                (UINT)sizeof(g_vol.sim.work_mem)));
    EXAMPLE_CHECK(lx_nand_flash_open_extended(&g_vol.flash, "NAND_FS", lx_ex_nand_sim_driver_init,
                                              &g_vol.sim, g_vol.sim.work_mem,
                                              (UINT)sizeof(g_vol.sim.work_mem)));

    EXAMPLE_CHECK(fx_media_format(&g_vol.media, fx_ex_lx_nand_sim_driver, &g_vol, g_vol.cache,
                                  (UINT)sizeof(g_vol.cache), "LX_NAND", 1u, root_entries, 0u,
                                  LX_EX_NAND_LOGICAL_SECTORS, LX_EX_NAND_BYTES_PER_PAGE, 1u, 1u,
                                  1u));
    EXAMPLE_CHECK(fx_media_open(&g_vol.media, "LX_NAND", fx_ex_lx_nand_sim_driver, &g_vol,
                                g_vol.cache, (ULONG)sizeof(g_vol.cache)));

    /* 2. 写入持久配置文件与临时文件。 */
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "CFG.INI"));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "CFG.INI", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_write(&g_file, (VOID *)(uintptr_t)k_cfg, cfg_len));
    EXAMPLE_CHECK(fx_file_close(&g_file));

    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "TEMP.DAT"));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "TEMP.DAT", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_write(&g_file, (VOID *)(uintptr_t)k_tmp, (ULONG)(sizeof(k_tmp) - 1u)));
    EXAMPLE_CHECK(fx_file_close(&g_file));
    EXAMPLE_CHECK(fx_media_flush(&g_vol.media));

    /* 3. 删除临时文件，触发 FX_DRIVER_RELEASE_SECTORS -> lx_nand_flash_sector_release()。 */
    EXAMPLE_CHECK(fx_media_space_available(&g_vol.media, &free_before_del));
    ULONG releases = g_vol.flash.lx_nand_flash_diagnostic_sector_release_requests;
    EXAMPLE_CHECK(fx_file_delete(&g_vol.media, "TEMP.DAT"));
    EXAMPLE_CHECK(fx_media_flush(&g_vol.media));
    EXAMPLE_CHECK(fx_media_space_available(&g_vol.media, &free_after_del));
    EXAMPLE_ASSERT(free_after_del == free_before_del + LX_EX_NAND_BYTES_PER_PAGE);
    EXAMPLE_ASSERT(g_vol.flash.lx_nand_flash_diagnostic_sector_release_requests == releases + 1u);
    EXAMPLE_LOG_INFO(TAG, "deleted TEMP.DAT: free %lu -> %lu B, lx_releases=%lu", free_before_del,
                     free_after_del, g_vol.flash.lx_nand_flash_diagnostic_sector_release_requests);

    /* 4. 依序关闭 FileX 与 LevelX NAND，随后免格式化重开并校验 CFG.INI 完整存在。 */
    EXAMPLE_CHECK(fx_media_close(&g_vol.media));
    EXAMPLE_CHECK(lx_nand_flash_close(&g_vol.flash));

    EXAMPLE_CHECK(lx_nand_flash_open_extended(&g_vol.flash, "NAND_FS", lx_ex_nand_sim_driver_init,
                                              &g_vol.sim, g_vol.sim.work_mem,
                                              (UINT)sizeof(g_vol.sim.work_mem)));
    EXAMPLE_CHECK(fx_media_open(&g_vol.media, "LX_NAND", fx_ex_lx_nand_sim_driver, &g_vol,
                                g_vol.cache, (ULONG)sizeof(g_vol.cache)));

    EXAMPLE_CHECK_STATUS(fx_file_open(&g_vol.media, &g_file, "TEMP.DAT", FX_OPEN_FOR_READ),
                         FX_NOT_FOUND);
    memset(g_read_buf, 0, sizeof(g_read_buf));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "CFG.INI", FX_OPEN_FOR_READ));
    EXAMPLE_CHECK(fx_file_read(&g_file, g_read_buf, (ULONG)(sizeof(g_read_buf) - 1u), &actual));
    EXAMPLE_CHECK(fx_file_close(&g_file));
    EXAMPLE_ASSERT(actual == cfg_len && memcmp(g_read_buf, k_cfg, cfg_len) == 0);

    EXAMPLE_LOG_INFO(TAG, "[SIM] remount CFG.INI='%s' (reads=%lu writes=%lu erases=%lu)",
                     g_read_buf, g_vol.sim.page_reads, g_vol.sim.page_writes,
                     g_vol.sim.block_erases);

    EXAMPLE_CHECK(fx_media_close(&g_vol.media));
    EXAMPLE_CHECK(lx_nand_flash_close(&g_vol.flash));
    EXAMPLE_LOG_INFO(TAG, "PASS: FileX + LevelX NAND verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX、LevelX NAND 并创建联合文件系统线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();
    lx_nand_flash_initialize();

    return tx_thread_create(&g_worker_thread, "lx_fx_nand", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), LX_EX_THREAD_PRIO, LX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
