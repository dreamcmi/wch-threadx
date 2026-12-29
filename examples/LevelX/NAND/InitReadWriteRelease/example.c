/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief LevelX NAND 初始化、格式化、逻辑扇区读写与释放示例（基于 RAM 模拟 NAND 后端）。
 */
#include "lx_example_common.h"

#define TAG "LX_NAND_RW"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[LX_EX_STACK_SIZE];
static LX_NAND_FLASH g_nand;
static LX_EX_NAND_SIM g_sim;
static ULONG g_write_buf[LX_EX_NAND_WORDS_PER_PAGE];
static ULONG g_read_buf[LX_EX_NAND_WORDS_PER_PAGE];

/** @brief 填充确定性测试页数据。 */
static void fill_page(ULONG *buf, ULONG sector, ULONG version)
{
    for (ULONG i = 0u; i < LX_EX_NAND_WORDS_PER_PAGE; ++i)
    {
        buf[i] = ((version & 0xFFu) << 24u) | ((sector & 0xFFu) << 16u) | i;
    }
}

/** @brief 工作线程入口：演示 NAND 格式化、打开、写/读/覆写/释放与免格式化重开校验。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    lx_ex_nand_sim_reset(&g_sim);
    EXAMPLE_LOG_INFO(TAG, "[SIM] NAND: %u blocks x %u pages x %u B (spare %u B)", LX_EX_NAND_BLOCKS,
                     LX_EX_NAND_PAGES_PER_BLOCK, LX_EX_NAND_BYTES_PER_PAGE, LX_EX_NAND_SPARE_BYTES);

    /* 1. 首次使用必须先格式化再打开，传入 LevelX 内部元数据表与页缓冲所需的静态工作内存。 */
    EXAMPLE_CHECK(lx_nand_flash_format_extended(&g_nand, "NAND_RW", lx_ex_nand_sim_driver_init,
                                                &g_sim, g_sim.work_mem,
                                                (UINT)sizeof(g_sim.work_mem)));
    EXAMPLE_CHECK(lx_nand_flash_open_extended(&g_nand, "NAND_RW", lx_ex_nand_sim_driver_init,
                                              &g_sim, g_sim.work_mem,
                                              (UINT)sizeof(g_sim.work_mem)));

    /* 2. 写入逻辑扇区 0~3 并逐一读回验证。 */
    for (ULONG sec = 0u; sec < 4u; ++sec)
    {
        fill_page(g_write_buf, sec, 1u);
        EXAMPLE_CHECK(lx_nand_flash_sector_write(&g_nand, sec, g_write_buf));
    }
    for (ULONG sec = 0u; sec < 4u; ++sec)
    {
        fill_page(g_write_buf, sec, 1u);
        memset(g_read_buf, 0, sizeof(g_read_buf));
        EXAMPLE_CHECK(lx_nand_flash_sector_read(&g_nand, sec, g_read_buf));
        EXAMPLE_ASSERT(memcmp(g_write_buf, g_read_buf, sizeof(g_read_buf)) == 0);
    }
    EXAMPLE_LOG_INFO(TAG, "wrote & verified logical sectors 0..3");

    /* 3. 覆写逻辑扇区 1（V2），验证读回最新内容。 */
    fill_page(g_write_buf, 1u, 2u);
    EXAMPLE_CHECK(lx_nand_flash_sector_write(&g_nand, 1u, g_write_buf));
    memset(g_read_buf, 0, sizeof(g_read_buf));
    EXAMPLE_CHECK(lx_nand_flash_sector_read(&g_nand, 1u, g_read_buf));
    EXAMPLE_ASSERT(memcmp(g_write_buf, g_read_buf, sizeof(g_read_buf)) == 0);

    /* 4. 释放逻辑扇区 2：在 LevelX NAND 中，读取未写或已释放扇区返回全 0xFF 与 LX_SUCCESS。 */
    EXAMPLE_CHECK(lx_nand_flash_sector_release(&g_nand, 2u));
    memset(g_read_buf, 0, sizeof(g_read_buf));
    EXAMPLE_CHECK(lx_nand_flash_sector_read(&g_nand, 2u, g_read_buf));
    for (ULONG i = 0u; i < LX_EX_NAND_WORDS_PER_PAGE; ++i)
    {
        EXAMPLE_ASSERT(g_read_buf[i] == LX_ALL_ONES);
    }
    EXAMPLE_LOG_INFO(TAG, "released sector 2 -> read returns all 0xFF");

    /* 5. 关闭并免格式化重开，验证有效扇区 1（V2）和 3（V1）持久保存。 */
    EXAMPLE_CHECK(lx_nand_flash_close(&g_nand));
    EXAMPLE_CHECK(lx_nand_flash_open_extended(&g_nand, "NAND_RW", lx_ex_nand_sim_driver_init,
                                              &g_sim, g_sim.work_mem,
                                              (UINT)sizeof(g_sim.work_mem)));

    fill_page(g_write_buf, 1u, 2u);
    EXAMPLE_CHECK(lx_nand_flash_sector_read(&g_nand, 1u, g_read_buf));
    EXAMPLE_ASSERT(memcmp(g_write_buf, g_read_buf, sizeof(g_read_buf)) == 0);

    fill_page(g_write_buf, 3u, 1u);
    EXAMPLE_CHECK(lx_nand_flash_sector_read(&g_nand, 3u, g_read_buf));
    EXAMPLE_ASSERT(memcmp(g_write_buf, g_read_buf, sizeof(g_read_buf)) == 0);

    EXAMPLE_CHECK(lx_nand_flash_close(&g_nand));
    EXAMPLE_LOG_INFO(TAG, "PASS: NAND InitReadWriteRelease verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 LevelX NAND 子系统并创建读写演示线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    lx_nand_flash_initialize();

    return tx_thread_create(&g_worker_thread, "lx_nand_rw", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), LX_EX_THREAD_PRIO, LX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
