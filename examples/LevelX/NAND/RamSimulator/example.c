/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief LevelX NAND RAM 模拟器驱动接口适配详解（软件模拟）：展示 OOB 布局、工作内存与批量扇区
 * API。
 */
#include "lx_example_common.h"

#define TAG "LX_NAND_SIM"
#define BATCH_SECTORS 3u

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[LX_EX_STACK_SIZE];
static LX_NAND_FLASH g_nand;
static LX_EX_NAND_SIM g_sim;
static ULONG g_batch_write[BATCH_SECTORS * LX_EX_NAND_WORDS_PER_PAGE];
static ULONG g_batch_read[BATCH_SECTORS * LX_EX_NAND_WORDS_PER_PAGE];

/** @brief 工作线程入口：打印模拟 NAND 驱动注册参数、OOB 分区与工作内存划分，并演示多扇区连续读写。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    lx_ex_nand_sim_reset(&g_sim);
    EXAMPLE_LOG_INFO(TAG, "[SIM] NAND RAM simulator footprint: array=%lu B work_mem=%lu B",
                     (ULONG)sizeof(g_sim.blocks), (ULONG)sizeof(g_sim.work_mem));

    /* 1. 格式化并打开模拟 NAND，检查驱动初始化回调写入的几何与 Spare/OOB 布局参数。 */
    EXAMPLE_CHECK(lx_nand_flash_format_extended(&g_nand, "NAND_SIM", lx_ex_nand_sim_driver_init,
                                                &g_sim, g_sim.work_mem,
                                                (UINT)sizeof(g_sim.work_mem)));
    EXAMPLE_CHECK(lx_nand_flash_open_extended(&g_nand, "NAND_SIM", lx_ex_nand_sim_driver_init,
                                              &g_sim, g_sim.work_mem,
                                              (UINT)sizeof(g_sim.work_mem)));

    EXAMPLE_LOG_INFO(TAG, "geometry: blocks=%lu pages/blk=%lu bytes/page=%lu total_pages=%lu",
                     g_nand.lx_nand_flash_total_blocks, g_nand.lx_nand_flash_pages_per_block,
                     g_nand.lx_nand_flash_bytes_per_page, g_nand.lx_nand_flash_total_pages);
    EXAMPLE_LOG_INFO(
        TAG, "spare OOB: total=%lu data1=[%lu+%lu] data2=[%lu+%lu] ecc=[%u+%u]",
        g_nand.lx_nand_flash_spare_total_length, g_nand.lx_nand_flash_spare_data1_offset,
        g_nand.lx_nand_flash_spare_data1_length, g_nand.lx_nand_flash_spare_data2_offset,
        g_nand.lx_nand_flash_spare_data2_length, LX_EX_NAND_ECC_POS, LX_EX_NAND_ECC_LEN);
    EXAMPLE_LOG_INFO(
        TAG, "work mem slices: map=%lu erase=%lu status=%lu page_buf=%u",
        g_nand.lx_nand_flash_block_mapping_table_size, g_nand.lx_nand_flash_erase_count_table_size,
        g_nand.lx_nand_flash_block_status_table_size, g_nand.lx_nand_flash_page_buffer_size);

    /* 2. 使用批量多扇区接口 lx_nand_flash_sectors_write/read/release 验证驱动多页回调协作。 */
    for (ULONG i = 0u; i < EXAMPLE_ARRAY_SIZE(g_batch_write); ++i)
    {
        g_batch_write[i] = 0xAA000000UL | (i * 13u);
    }
    EXAMPLE_CHECK(lx_nand_flash_sectors_write(&g_nand, 0u, g_batch_write, BATCH_SECTORS));

    memset(g_batch_read, 0, sizeof(g_batch_read));
    EXAMPLE_CHECK(lx_nand_flash_sectors_read(&g_nand, 0u, g_batch_read, BATCH_SECTORS));
    EXAMPLE_ASSERT(memcmp(g_batch_write, g_batch_read, sizeof(g_batch_read)) == 0);
    EXAMPLE_LOG_INFO(TAG, "batch R/W %u sectors OK: page_reads=%lu page_writes=%lu erases=%lu",
                     BATCH_SECTORS, g_sim.page_reads, g_sim.page_writes, g_sim.block_erases);

    /* 3. 批量释放逻辑扇区 0..2，确认读回全部恢复为 0xFFFFFFFF。 */
    EXAMPLE_CHECK(lx_nand_flash_sectors_release(&g_nand, 0u, BATCH_SECTORS));
    EXAMPLE_CHECK(lx_nand_flash_sectors_read(&g_nand, 0u, g_batch_read, BATCH_SECTORS));
    for (ULONG i = 0u; i < EXAMPLE_ARRAY_SIZE(g_batch_read); ++i)
    {
        EXAMPLE_ASSERT(g_batch_read[i] == LX_ALL_ONES);
    }

    EXAMPLE_CHECK(lx_nand_flash_close(&g_nand));
    EXAMPLE_LOG_INFO(TAG, "PASS: NAND RamSimulator contract verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 LevelX NAND 并创建驱动适配详解线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    lx_nand_flash_initialize();

    return tx_thread_create(&g_worker_thread, "lx_nand_sim", worker_thread_entry, 0u,
                            g_worker_stack, sizeof(g_worker_stack), LX_EX_THREAD_PRIO,
                            LX_EX_THREAD_PRIO, TX_NO_TIME_SLICE, TX_AUTO_START);
}
