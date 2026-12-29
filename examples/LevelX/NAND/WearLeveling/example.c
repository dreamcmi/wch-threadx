/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief LevelX NAND 磨损均衡验证示例：高频覆写逻辑扇区并统计各物理块的擦写分布。
 */
#include "lx_example_common.h"

#define TAG "LX_NAND_WL"
#define NAND_WL_ROUNDS 28u

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[LX_EX_STACK_SIZE];
static LX_NAND_FLASH g_nand;
static LX_EX_NAND_SIM g_sim;
static ULONG g_write_buf[LX_EX_NAND_WORDS_PER_PAGE];
static ULONG g_read_buf[LX_EX_NAND_WORDS_PER_PAGE];

/** @brief 工作线程入口：反复覆写热点扇区 0（触发块搬移与块轮换擦除），输出物理块擦除分布。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    lx_ex_nand_sim_reset(&g_sim);
    EXAMPLE_CHECK(lx_nand_flash_format_extended(&g_nand, "NAND_WL", lx_ex_nand_sim_driver_init,
                                                &g_sim, g_sim.work_mem,
                                                (UINT)sizeof(g_sim.work_mem)));
    EXAMPLE_CHECK(lx_nand_flash_open_extended(&g_nand, "NAND_WL", lx_ex_nand_sim_driver_init,
                                              &g_sim, g_sim.work_mem,
                                              (UINT)sizeof(g_sim.work_mem)));

    /* 先写入同组内的伴随扇区 1，验证块满搬移时邻近有效页被完整保留。 */
    for (ULONG i = 0u; i < LX_EX_NAND_WORDS_PER_PAGE; ++i)
    {
        g_write_buf[i] = 0x51DE0000UL | i;
    }
    EXAMPLE_CHECK(lx_nand_flash_sector_write(&g_nand, 1u, g_write_buf));

    /* 高频覆写逻辑扇区 0：每次页顺写满一个块后触发异块搬移与旧块擦除，由空闲链表轮换分配物理块。 */
    EXAMPLE_LOG_INFO(TAG, "overwriting logical sector 0 for %u rounds...", NAND_WL_ROUNDS);
    for (ULONG iter = 1u; iter <= NAND_WL_ROUNDS; ++iter)
    {
        for (ULONG i = 0u; i < LX_EX_NAND_WORDS_PER_PAGE; ++i)
        {
            g_write_buf[i] = (iter << 20u) ^ (i * 0x31u);
        }
        EXAMPLE_CHECK(lx_nand_flash_sector_write(&g_nand, 0u, g_write_buf));
    }

    /* 校验热点扇区 0 最新版本与邻近冷扇区 1 均完好无损。 */
    EXAMPLE_CHECK(lx_nand_flash_sector_read(&g_nand, 0u, g_read_buf));
    EXAMPLE_ASSERT(memcmp(g_write_buf, g_read_buf, sizeof(g_read_buf)) == 0);

    EXAMPLE_CHECK(lx_nand_flash_sector_read(&g_nand, 1u, g_read_buf));
    for (ULONG i = 0u; i < LX_EX_NAND_WORDS_PER_PAGE; ++i)
    {
        EXAMPLE_ASSERT(g_read_buf[i] == (0x51DE0000UL | i));
    }

    /* 打印所有物理块擦除分布（注意格式化初始擦除计入 1 次）。 */
    ULONG min_erases = 0xFFFFFFFFUL;
    ULONG max_erases = 0u;
    ULONG multi_erased_blocks = 0u;
    for (ULONG b = 0u; b < LX_EX_NAND_BLOCKS; ++b)
    {
        ULONG cnt = g_sim.erase_count[b];
        EXAMPLE_LOG_INFO(TAG, "  physical block %lu: erase_count=%lu (lx_rel=%u)", b, cnt,
                         (unsigned)g_nand.lx_nand_flash_erase_count_table[b]);
        if (cnt < min_erases)
        {
            min_erases = cnt;
        }
        if (cnt > max_erases)
        {
            max_erases = cnt;
        }
        if (cnt > 1u)
        {
            ++multi_erased_blocks;
        }
    }

    EXAMPLE_LOG_INFO(TAG, "summary: total_erases=%lu min=%lu max=%lu active_rotated_blocks=%lu",
                     g_sim.block_erases, min_erases, max_erases, multi_erased_blocks);
    EXAMPLE_ASSERT(multi_erased_blocks >= 2u);

    EXAMPLE_CHECK(lx_nand_flash_close(&g_nand));
    EXAMPLE_LOG_INFO(TAG, "PASS: NAND WearLeveling verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 LevelX NAND 并创建磨损均衡统计线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    lx_nand_flash_initialize();

    return tx_thread_create(&g_worker_thread, "lx_nand_wl", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), LX_EX_THREAD_PRIO, LX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
