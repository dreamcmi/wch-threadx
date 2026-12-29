/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief LevelX NAND 坏块管理与 256B ECC 纠错演示：坏块跳过、1-bit 翻转自动纠正与 2-bit 检错。
 */
#include "lx_example_common.h"

#define TAG "LX_NAND_ECC"
#define BAD_BLOCK_INDEX 5u

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[LX_EX_STACK_SIZE];
static LX_NAND_FLASH g_nand;
static LX_EX_NAND_SIM g_sim;
static ULONG g_write_buf[LX_EX_NAND_WORDS_PER_PAGE];
static ULONG g_read_buf[LX_EX_NAND_WORDS_PER_PAGE];
static _Alignas(4) UCHAR g_ecc_demo_page[256];

/** @brief 演示独立调用 256 字节软件 ECC 算法：正常校验、1-bit 自动纠正与 2-bit 报错。 */
static void demo_direct_256byte_ecc(void)
{
    UCHAR ecc[3];

    for (UINT i = 0u; i < sizeof(g_ecc_demo_page); ++i)
    {
        g_ecc_demo_page[i] = (UCHAR)((i * 7u + 0x23u) & 0xFFu);
    }

    /* 1. 计算 256 字节数据的 3 字节海明 ECC 码。 */
    EXAMPLE_CHECK(lx_nand_flash_256byte_ecc_compute(g_ecc_demo_page, ecc));
    EXAMPLE_CHECK(lx_nand_flash_256byte_ecc_check(g_ecc_demo_page, ecc));
    EXAMPLE_LOG_INFO(TAG, "direct ECC computed: %02x %02x %02x (clean=LX_SUCCESS)", ecc[0], ecc[1],
                     ecc[2]);

    /* 2. 注入 1-bit 翻转，校验算法返回 LX_NAND_ERROR_CORRECTED 并就地还原原始字节。 */
    UCHAR orig_byte = g_ecc_demo_page[42];
    g_ecc_demo_page[42] ^= 0x08u;
    EXAMPLE_CHECK_STATUS(lx_nand_flash_256byte_ecc_check(g_ecc_demo_page, ecc),
                         LX_NAND_ERROR_CORRECTED);
    EXAMPLE_ASSERT(g_ecc_demo_page[42] == orig_byte);
    EXAMPLE_LOG_INFO(TAG, "direct ECC 1-bit flip -> LX_NAND_ERROR_CORRECTED (restored 0x%02x)",
                     g_ecc_demo_page[42]);

    /* 3. 注入 2-bit 翻转，校验算法可靠检出不可纠正错误 LX_NAND_ERROR_NOT_CORRECTED。 */
    g_ecc_demo_page[10] ^= 0x01u;
    g_ecc_demo_page[99] ^= 0x80u;
    EXAMPLE_CHECK_STATUS(lx_nand_flash_256byte_ecc_check(g_ecc_demo_page, ecc),
                         LX_NAND_ERROR_NOT_CORRECTED);
    EXAMPLE_LOG_INFO(TAG, "direct ECC 2-bit flip -> LX_NAND_ERROR_NOT_CORRECTED");
}

/** @brief 工作线程入口：先验证 256B ECC 原语，再在模拟 NAND 上演示坏块跳过与实时读路径 1-bit 纠错。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    /* 阶段 1：直接调用 LevelX 官方 256B ECC API。 */
    demo_direct_256byte_ecc();

    /* 阶段 2：在模拟 NAND 中预置物理块 5 为出厂坏块，验证格式化与分配均自动绕过该块。 */
    lx_ex_nand_sim_reset(&g_sim);
    lx_ex_nand_sim_mark_bad_block(&g_sim, BAD_BLOCK_INDEX);

    EXAMPLE_CHECK(lx_nand_flash_format_extended(&g_nand, "NAND_ECC", lx_ex_nand_sim_driver_init,
                                                &g_sim, g_sim.work_mem,
                                                (UINT)sizeof(g_sim.work_mem)));
    /* 格式化扫描全部物理块，此时计数覆盖整片 NAND。 */
    EXAMPLE_ASSERT(g_nand.lx_nand_flash_bad_blocks == 1u);
    EXAMPLE_CHECK(lx_nand_flash_open_extended(&g_nand, "NAND_ECC", lx_ex_nand_sim_driver_init,
                                              &g_sim, g_sim.work_mem,
                                              (UINT)sizeof(g_sim.work_mem)));

    /* 打开时找到设备信息页即停止扫描，从恢复的状态表核对整片坏块。 */
    ULONG bad_blocks = 0u;
    for (ULONG block = 0u; block < LX_EX_NAND_BLOCKS; ++block)
    {
        if (g_nand.lx_nand_flash_block_status_table[block] == LX_NAND_BLOCK_STATUS_BAD)
        {
            ++bad_blocks;
        }
    }
    EXAMPLE_ASSERT(bad_blocks == 1u);
    EXAMPLE_ASSERT(g_nand.lx_nand_flash_block_status_table[BAD_BLOCK_INDEX] ==
                   LX_NAND_BLOCK_STATUS_BAD);
    EXAMPLE_ASSERT(g_sim.erase_count[BAD_BLOCK_INDEX] == 0u);
    EXAMPLE_LOG_INFO(TAG, "bad block %u skipped (bad_blocks=%lu erase_count[%u]=%lu)",
                     BAD_BLOCK_INDEX, bad_blocks, BAD_BLOCK_INDEX,
                     g_sim.erase_count[BAD_BLOCK_INDEX]);

    /* 阶段 3：写入逻辑扇区 0，定位其映射的物理块并向物理页注入 1-bit 翻转，验证透明纠错读回。 */
    for (ULONG i = 0u; i < LX_EX_NAND_WORDS_PER_PAGE; ++i)
    {
        g_write_buf[i] = 0xEC000000UL | (i * 0x101u);
    }
    EXAMPLE_CHECK(lx_nand_flash_sector_write(&g_nand, 0u, g_write_buf));

    ULONG mapped_block = g_nand.lx_nand_flash_block_mapping_table[0];
    EXAMPLE_ASSERT(mapped_block != LX_NAND_BLOCK_UNMAPPED && mapped_block != BAD_BLOCK_INDEX);
    EXAMPLE_LOG_INFO(TAG, "sector 0 mapped to good physical block %lu, injecting 1-bit flip...",
                     mapped_block);

    lx_ex_nand_sim_inject_bit_flip(&g_sim, mapped_block, 0u, 17u, 3u);

    memset(g_read_buf, 0, sizeof(g_read_buf));
    EXAMPLE_CHECK(lx_nand_flash_sector_read(&g_nand, 0u, g_read_buf));
    EXAMPLE_ASSERT(memcmp(g_write_buf, g_read_buf, sizeof(g_read_buf)) == 0);
    EXAMPLE_ASSERT(g_sim.ecc_corrected_count == 1u);
    EXAMPLE_ASSERT(g_nand.lx_nand_flash_page_corrections == 1u);
    EXAMPLE_LOG_INFO(TAG, "live read repaired 1-bit flip cleanly (page_corrections=%lu)",
                     g_nand.lx_nand_flash_page_corrections);

    EXAMPLE_CHECK(lx_nand_flash_close(&g_nand));
    EXAMPLE_LOG_INFO(TAG, "PASS: NAND BadBlockAndEcc verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 LevelX NAND 并创建坏块与 ECC 演示线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    lx_nand_flash_initialize();

    return tx_thread_create(&g_worker_thread, "lx_nand_ecc", worker_thread_entry, 0u,
                            g_worker_stack, sizeof(g_worker_stack), LX_EX_THREAD_PRIO,
                            LX_EX_THREAD_PRIO, TX_NO_TIME_SLICE, TX_AUTO_START);
}
