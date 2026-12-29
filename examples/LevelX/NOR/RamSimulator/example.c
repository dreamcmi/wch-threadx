/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief LevelX NOR RAM 模拟器物理规则演示（软件模拟）：演示 1->0 编程约束、禁止 0->1 与整块擦除。
 */
#include "lx_example_common.h"

#define TAG "LX_NOR_SIM"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[LX_EX_STACK_SIZE];
static LX_NOR_FLASH g_nor;
static LX_EX_NOR_SIM g_sim;
static ULONG g_buf[LX_EX_NOR_SECTOR_WORDS];

/** @brief 清除写缓冲残留，读回后逐字校验完整逻辑扇区。 */
static void verify_sector(ULONG expected)
{
    memset(g_buf, expected == 0u ? 0xFF : 0x00, sizeof(g_buf));
    EXAMPLE_CHECK(lx_nor_flash_sector_read(&g_nor, 0u, g_buf));
    for (ULONG i = 0u; i < LX_EX_NOR_SECTOR_WORDS; ++i)
    {
        EXAMPLE_ASSERT(g_buf[i] == expected);
    }
}

/** @brief 工作线程入口：先直接验证底层 NOR 1->0 物理限制，再演示 LevelX 在其上透明覆写。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_LOG_INFO(TAG, "[SIM] NOR RAM simulator: %u blocks x %u sectors x %u B (%lu B)",
                     LX_EX_NOR_BLOCKS, LX_EX_NOR_SECTORS_PER_BLOCK, LX_EX_NOR_SECTOR_BYTES,
                     (ULONG)sizeof(g_sim.memory));

    /* 阶段 1：直接检验 NOR 物理特性（仅允许将 1 编程为 0；将 0 改回 1 必须整块擦除）。 */
    lx_ex_nor_sim_reset(&g_sim);
    EXAMPLE_ASSERT(g_sim.memory[0] == 0xFFFFFFFFUL);

    /* 合法 1->0 编程：0xFFFFFFFF -> 0xFFFF00FF -> 0x00FF00FF。 */
    EXAMPLE_CHECK(lx_ex_nor_sim_raw_write_word(&g_sim, 0u, 0xFFFF00FFUL));
    EXAMPLE_CHECK(lx_ex_nor_sim_raw_write_word(&g_sim, 0u, 0x00FF00FFUL));
    EXAMPLE_ASSERT(g_sim.memory[0] == 0x00FF00FFUL);
    EXAMPLE_LOG_INFO(TAG, "phase1: 1->0 programming OK, word0=0x%08lx", g_sim.memory[0]);

    /* 非法 0->1 编程：试图将低位已清零的字节改回 1，模拟器必须拦截并返回 LX_INVALID_WRITE。 */
    EXAMPLE_CHECK_STATUS(lx_ex_nor_sim_raw_write_word(&g_sim, 0u, 0x00FF11FFUL), LX_INVALID_WRITE);
    EXAMPLE_ASSERT(g_sim.memory[0] == 0x00FF00FFUL);
    EXAMPLE_ASSERT(g_sim.illegal_write_count == 1u);
    EXAMPLE_LOG_INFO(TAG, "phase1: 0->1 overwrite blocked (LX_INVALID_WRITE, count=%lu)",
                     g_sim.illegal_write_count);

    /* 阶段 2：全片擦除回 0xFF，再交由 LevelX 管理，先写 0x00 再覆写 0xAA。 */
    lx_ex_nor_sim_reset(&g_sim);
    EXAMPLE_CHECK(lx_nor_flash_open_extended(&g_nor, "NOR_SIM", lx_ex_nor_sim_driver_init, &g_sim));

    /* 先将逻辑扇区 0 全部写为 0x00000000。 */
    memset(g_buf, 0x00, sizeof(g_buf));
    EXAMPLE_CHECK(lx_nor_flash_sector_write(&g_nor, 0u, g_buf));
    verify_sector(0u);

    /* 再将同一逻辑扇区 0 覆写为 0xAAAAAAAA（大量 0->1 翻转），LevelX 自动异地写入新物理扇区。 */
    memset(g_buf, 0xAA, sizeof(g_buf));
    EXAMPLE_CHECK(lx_nor_flash_sector_write(&g_nor, 0u, g_buf));

    verify_sector(0xAAAAAAAAUL);
    EXAMPLE_ASSERT(g_sim.illegal_write_count == 0u);
    EXAMPLE_LOG_INFO(
        TAG, "phase2: LevelX abstracted 0x00->0xAA overwrite cleanly (reads=%lu writes=%lu)",
        g_sim.read_calls, g_sim.write_calls);

    EXAMPLE_CHECK(lx_nor_flash_close(&g_nor));
    EXAMPLE_LOG_INFO(TAG, "PASS: NOR RamSimulator rules verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 LevelX NOR 并创建模拟驱动教学线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    lx_nor_flash_initialize();

    return tx_thread_create(&g_worker_thread, "lx_nor_sim", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), LX_EX_THREAD_PRIO, LX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
