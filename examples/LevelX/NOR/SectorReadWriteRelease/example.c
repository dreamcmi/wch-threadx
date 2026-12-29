/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief LevelX NOR 逻辑扇区读写、覆写与释放示例（基于 RAM 模拟 NOR 后端）。
 */
#include "lx_example_common.h"

#define TAG "LX_NOR_RW"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[LX_EX_STACK_SIZE];
static LX_NOR_FLASH g_nor;
static LX_EX_NOR_SIM g_sim;
static ULONG g_write_buf[LX_EX_NOR_SECTOR_WORDS];
static ULONG g_read_buf[LX_EX_NOR_SECTOR_WORDS];

/** @brief 用确定性字节模式填充一个 512 B 逻辑扇区缓冲。 */
static void fill_sector_pattern(ULONG *buf, ULONG sector, ULONG version)
{
    for (ULONG i = 0u; i < LX_EX_NOR_SECTOR_WORDS; ++i)
    {
        buf[i] = ((version & 0xFFu) << 24u) | ((sector & 0xFFu) << 16u) | (i & 0xFFFFu);
    }
}

/** @brief 验证未映射扇区的首次读取会分配一个已擦除的物理扇区。
 *  @param sector 此前未写入或已释放的逻辑扇区号。
 */
static void verify_unmapped_read(ULONG sector)
{
    ULONG mapped = g_nor.lx_nor_flash_mapped_physical_sectors;
    ULONG available = g_nor.lx_nor_flash_free_physical_sectors;

    memset(g_read_buf, 0, sizeof(g_read_buf));
    EXAMPLE_CHECK(lx_nor_flash_sector_read(&g_nor, sector, g_read_buf));
    EXAMPLE_ASSERT(g_nor.lx_nor_flash_mapped_physical_sectors == mapped + 1u);
    EXAMPLE_ASSERT(g_nor.lx_nor_flash_free_physical_sectors + 1u == available);
    for (ULONG i = 0u; i < LX_EX_NOR_SECTOR_WORDS; ++i)
    {
        EXAMPLE_ASSERT(g_read_buf[i] == LX_ALL_ONES);
    }
    EXAMPLE_LOG_INFO(TAG, "unmapped sector %lu read: allocated, all 0xFF", sector);
}

/** @brief 工作线程入口：演示未映射扇区的读取、多扇区写入、覆写及释放。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    lx_ex_nor_sim_reset(&g_sim);
    EXAMPLE_CHECK(lx_nor_flash_open_extended(&g_nor, "NOR_RW", lx_ex_nor_sim_driver_init, &g_sim));

    /* 1. 有空闲空间时，读取尚未写入的逻辑扇区会建立映射。 */
    verify_unmapped_read(0u);

    /* 2. 写入逻辑扇区 0~3 并逐一读回比对。 */
    for (ULONG sec = 0u; sec < 4u; ++sec)
    {
        fill_sector_pattern(g_write_buf, sec, 1u);
        EXAMPLE_CHECK(lx_nor_flash_sector_write(&g_nor, sec, g_write_buf));
    }
    for (ULONG sec = 0u; sec < 4u; ++sec)
    {
        fill_sector_pattern(g_write_buf, sec, 1u);
        memset(g_read_buf, 0, sizeof(g_read_buf));
        EXAMPLE_CHECK(lx_nor_flash_sector_read(&g_nor, sec, g_read_buf));
        EXAMPLE_ASSERT(memcmp(g_write_buf, g_read_buf, sizeof(g_read_buf)) == 0);
    }
    EXAMPLE_LOG_INFO(TAG, "wrote & verified 4 sectors: mapped=%lu obsolete=%lu free=%lu",
                     g_nor.lx_nor_flash_mapped_physical_sectors,
                     g_nor.lx_nor_flash_obsolete_physical_sectors,
                     g_nor.lx_nor_flash_free_physical_sectors);

    /* 3. 覆写逻辑扇区 1（V2）：旧物理扇区标废（obsolete +1），无需原地擦除即可原子更新。 */
    ULONG obs_before = g_nor.lx_nor_flash_obsolete_physical_sectors;
    fill_sector_pattern(g_write_buf, 1u, 2u);
    EXAMPLE_CHECK(lx_nor_flash_sector_write(&g_nor, 1u, g_write_buf));
    EXAMPLE_ASSERT(g_nor.lx_nor_flash_obsolete_physical_sectors >= obs_before + 1u);

    memset(g_read_buf, 0, sizeof(g_read_buf));
    EXAMPLE_CHECK(lx_nor_flash_sector_read(&g_nor, 1u, g_read_buf));
    EXAMPLE_ASSERT(memcmp(g_write_buf, g_read_buf, sizeof(g_read_buf)) == 0);
    EXAMPLE_LOG_INFO(TAG, "overwrote sector 1 (V2): mapped=%lu obsolete=%lu",
                     g_nor.lx_nor_flash_mapped_physical_sectors,
                     g_nor.lx_nor_flash_obsolete_physical_sectors);

    /* 4. 重复释放能确认映射已解除。随后首次读取将重新建立映射。 */
    EXAMPLE_CHECK(lx_nor_flash_sector_release(&g_nor, 2u));
    EXAMPLE_ASSERT(g_nor.lx_nor_flash_mapped_physical_sectors == 3u);
    EXAMPLE_CHECK_STATUS(lx_nor_flash_sector_release(&g_nor, 2u), LX_SECTOR_NOT_FOUND);
    EXAMPLE_LOG_INFO(TAG, "released sector 2: mapped=%lu obsolete=%lu",
                     g_nor.lx_nor_flash_mapped_physical_sectors,
                     g_nor.lx_nor_flash_obsolete_physical_sectors);
    verify_unmapped_read(2u);

    EXAMPLE_CHECK(lx_nor_flash_close(&g_nor));
    EXAMPLE_LOG_INFO(TAG, "PASS: NOR SectorReadWriteRelease verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 LevelX NOR 并创建扇区读写演示线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    lx_nor_flash_initialize();

    return tx_thread_create(&g_worker_thread, "lx_nor_rw", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), LX_EX_THREAD_PRIO, LX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
