/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief LevelX NOR 磨损均衡验证示例：高频覆写同一热点逻辑扇区，统计各物理块擦除次数分布。
 */
#include "lx_example_common.h"

#define TAG "LX_NOR_WL"
/* 预留首次填充、跨过擦除差值阈值及后续回收各一轮，覆盖冷数据所在块的迁移。 */
#define WL_PASSES (LX_NOR_FLASH_MAX_ERASE_COUNT_DELTA + 3u)
#define WL_HOT_WRITES (LX_EX_NOR_BLOCKS * (LX_EX_NOR_SECTORS_PER_BLOCK - 1u) * WL_PASSES)

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[LX_EX_STACK_SIZE];
static LX_NOR_FLASH g_nor;
static LX_EX_NOR_SIM g_sim;
static ULONG g_write_buf[LX_EX_NOR_SECTOR_WORDS];
static ULONG g_read_buf[LX_EX_NOR_SECTOR_WORDS];

/** @brief 工作线程入口：写入冷数据扇区 1，再对热点扇区 0 反复覆写，验证全部物理块均匀磨损。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    lx_ex_nor_sim_reset(&g_sim);
    EXAMPLE_CHECK(lx_nor_flash_open_extended(&g_nor, "NOR_WL", lx_ex_nor_sim_driver_init, &g_sim));

    /* 写入一个长期不改动的“冷数据”扇区 1，验证静态数据也能被磨损均衡迁移而不卡死低磨损块。 */
    for (ULONG i = 0u; i < LX_EX_NOR_SECTOR_WORDS; ++i)
    {
        g_write_buf[i] = 0xC01D0000UL | i;
    }
    EXAMPLE_CHECK(lx_nor_flash_sector_write(&g_nor, 1u, g_write_buf));

    /* 连续高频覆写同一个“热点”逻辑扇区 0。 */
    EXAMPLE_LOG_INFO(TAG, "overwriting hot sector 0 for %u rounds across %u physical blocks...",
                     WL_HOT_WRITES, LX_EX_NOR_BLOCKS);
    for (ULONG iter = 1u; iter <= WL_HOT_WRITES; ++iter)
    {
        for (ULONG i = 0u; i < LX_EX_NOR_SECTOR_WORDS; ++i)
        {
            g_write_buf[i] = (iter << 16u) ^ (i * 0x101u);
        }
        EXAMPLE_CHECK(lx_nor_flash_sector_write(&g_nor, 0u, g_write_buf));

        if ((iter % 12u) == 0u || iter == WL_HOT_WRITES)
        {
            EXAMPLE_CHECK(lx_nor_flash_sector_read(&g_nor, 0u, g_read_buf));
            EXAMPLE_ASSERT(memcmp(g_write_buf, g_read_buf, sizeof(g_read_buf)) == 0);
        }
    }

    /* 确认冷数据扇区 1 在经历多轮块回收搬移后依旧完好无损。 */
    EXAMPLE_CHECK(lx_nor_flash_sector_read(&g_nor, 1u, g_read_buf));
    for (ULONG i = 0u; i < LX_EX_NOR_SECTOR_WORDS; ++i)
    {
        EXAMPLE_ASSERT(g_read_buf[i] == (0xC01D0000UL | i));
    }

    /* 汇总并打印每个物理块的实际擦除次数分布。 */
    ULONG min_erases = 0xFFFFFFFFUL;
    ULONG max_erases = 0u;
    ULONG total_erases = 0u;
    for (ULONG b = 0u; b < LX_EX_NOR_BLOCKS; ++b)
    {
        ULONG cnt = g_sim.erase_count[b];
        EXAMPLE_LOG_INFO(TAG, "  physical block %lu: erase_count=%lu", b, cnt);
        if (cnt < min_erases)
        {
            min_erases = cnt;
        }
        if (cnt > max_erases)
        {
            max_erases = cnt;
        }
        total_erases += cnt;
    }

    ULONG delta = max_erases - min_erases;
    EXAMPLE_LOG_INFO(
        TAG, "wear distribution: total=%lu min=%lu max=%lu delta=%lu (lx_min=%lu lx_max=%lu)",
        total_erases, min_erases, max_erases, delta, g_nor.lx_nor_flash_minimum_erase_count,
        g_nor.lx_nor_flash_maximum_erase_count);
    /* 验证所有物理块均分担了擦除，且最大最小擦除差值受控在磨损均衡阈值范围内。 */
    EXAMPLE_ASSERT(total_erases == g_sim.erase_calls);
    EXAMPLE_ASSERT(min_erases >= 1u);
    EXAMPLE_ASSERT(delta <= (ULONG)(LX_NOR_FLASH_MAX_ERASE_COUNT_DELTA + 2u));

    EXAMPLE_CHECK(lx_nor_flash_close(&g_nor));
    EXAMPLE_LOG_INFO(TAG, "PASS: NOR WearLeveling verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 LevelX NOR 并创建磨损均衡验证线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    lx_nor_flash_initialize();

    return tx_thread_create(&g_worker_thread, "lx_nor_wl", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), LX_EX_THREAD_PRIO, LX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
