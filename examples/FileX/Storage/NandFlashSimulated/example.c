/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX + LevelX NAND RAM 模拟器示例（软件模拟）：演示 FileX 挂载模拟 NAND Flash
 * 与掉电重开校验。
 */
#include "fx_example_common.h"
#include "lx_example_common.h"

#define TAG "FX_NAND_SIM"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[LX_EX_STACK_SIZE];
static FX_EX_LX_NAND_VOLUME g_vol;
static FX_FILE g_file;
static CHAR g_read_buf[128];

/** @brief 工作线程入口：格式化模拟 NAND -> 建立 FileX FAT12 -> 写入/卸载 -> 免格式化重开校验。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    static const CHAR k_payload[] = "FileX over LevelX NAND RAM Simulator (software-emulated)";
    const ULONG len = (ULONG)(sizeof(k_payload) - 1u);
    const UINT root_entries = (LX_EX_NAND_BYTES_PER_PAGE <= 256u) ? 8u : 16u;
    ULONG actual = 0u;

    memset(&g_vol, 0, sizeof(g_vol));
    lx_ex_nand_sim_reset(&g_vol.sim);

    EXAMPLE_LOG_INFO(TAG, "[SIM] NAND geometry: %u blocks x %u pages x %u B (%u logical sectors)",
                     LX_EX_NAND_BLOCKS, LX_EX_NAND_PAGES_PER_BLOCK, LX_EX_NAND_BYTES_PER_PAGE,
                     LX_EX_NAND_LOGICAL_SECTORS);

    /* 1. 首次格式化并打开 LevelX NAND 模拟器实例。 */
    EXAMPLE_CHECK(lx_nand_flash_format_extended(
        &g_vol.flash, "NAND_SIM", lx_ex_nand_sim_driver_init, &g_vol.sim, g_vol.sim.work_mem,
        (UINT)sizeof(g_vol.sim.work_mem)));
    EXAMPLE_CHECK(lx_nand_flash_open_extended(&g_vol.flash, "NAND_SIM", lx_ex_nand_sim_driver_init,
                                              &g_vol.sim, g_vol.sim.work_mem,
                                              (UINT)sizeof(g_vol.sim.work_mem)));

    /* 2. 在 LevelX NAND 逻辑扇区之上格式化并打开 FileX FAT12 卷。 */
    EXAMPLE_CHECK(fx_media_format(&g_vol.media, fx_ex_lx_nand_sim_driver, &g_vol, g_vol.cache,
                                  (UINT)sizeof(g_vol.cache), "WCH_NAND", 1u, root_entries, 0u,
                                  LX_EX_NAND_LOGICAL_SECTORS, LX_EX_NAND_BYTES_PER_PAGE, 1u, 1u,
                                  1u));
    EXAMPLE_CHECK(fx_media_open(&g_vol.media, "NAND_FX", fx_ex_lx_nand_sim_driver, &g_vol,
                                g_vol.cache, (ULONG)sizeof(g_vol.cache)));

    /* 3. 创建并写入测试文件，随后依次卸载 FileX 与 LevelX NAND。 */
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "NAND.TXT"));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "NAND.TXT", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_write(&g_file, (VOID *)(uintptr_t)k_payload, len));
    EXAMPLE_CHECK(fx_file_close(&g_file));
    EXAMPLE_CHECK(fx_media_flush(&g_vol.media));
    EXAMPLE_CHECK(fx_media_close(&g_vol.media));
    EXAMPLE_CHECK(lx_nand_flash_close(&g_vol.flash));
    EXAMPLE_LOG_INFO(TAG, "wrote NAND.TXT and unmounted cleanly");

    /* 4. 免格式化重新打开 LevelX NAND 与 FileX，校验模拟 Flash 内数据完整持久化。 */
    EXAMPLE_CHECK(lx_nand_flash_open_extended(&g_vol.flash, "NAND_SIM", lx_ex_nand_sim_driver_init,
                                              &g_vol.sim, g_vol.sim.work_mem,
                                              (UINT)sizeof(g_vol.sim.work_mem)));
    EXAMPLE_CHECK(fx_media_open(&g_vol.media, "NAND_FX", fx_ex_lx_nand_sim_driver, &g_vol,
                                g_vol.cache, (ULONG)sizeof(g_vol.cache)));

    memset(g_read_buf, 0, sizeof(g_read_buf));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "NAND.TXT", FX_OPEN_FOR_READ));
    EXAMPLE_CHECK(fx_file_read(&g_file, g_read_buf, (ULONG)(sizeof(g_read_buf) - 1u), &actual));
    EXAMPLE_CHECK(fx_file_close(&g_file));

    EXAMPLE_ASSERT(actual == len && memcmp(g_read_buf, k_payload, len) == 0);
    EXAMPLE_LOG_INFO(TAG, "remount readback: '%s'", g_read_buf);
    EXAMPLE_LOG_INFO(TAG, "sim stats: reads=%lu writes=%lu erases=%lu ecc_fixed=%lu",
                     g_vol.sim.page_reads, g_vol.sim.page_writes, g_vol.sim.block_erases,
                     g_vol.sim.ecc_corrected_count);

    EXAMPLE_CHECK(fx_media_close(&g_vol.media));
    EXAMPLE_CHECK(lx_nand_flash_close(&g_vol.flash));
    EXAMPLE_LOG_INFO(TAG, "PASS: NandFlashSimulated verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX、LevelX NAND 并创建模拟 NAND 文件系统线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();
    lx_nand_flash_initialize();

    return tx_thread_create(&g_worker_thread, "fx_nand_sim", worker_thread_entry, 0u,
                            g_worker_stack, sizeof(g_worker_stack), LX_EX_THREAD_PRIO,
                            LX_EX_THREAD_PRIO, TX_NO_TIME_SLICE, TX_AUTO_START);
}
