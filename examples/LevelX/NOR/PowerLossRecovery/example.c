/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief LevelX NOR 掉电恢复示例：在覆写中途不同原子阶段注入模拟掉电，验证重开后数据零撕裂恢复。
 */
#include "lx_example_common.h"

#define TAG "LX_NOR_PWR"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[LX_EX_STACK_SIZE];
static LX_NOR_FLASH g_nor;
static LX_EX_NOR_SIM g_sim;
static ULONG g_v1_buf[LX_EX_NOR_SECTOR_WORDS];
static ULONG g_v2_buf[LX_EX_NOR_SECTOR_WORDS];
static ULONG g_read_buf[LX_EX_NOR_SECTOR_WORDS];

/** @brief 用指定版本号生成 512 B 校验数据。 */
static void fill_version(ULONG *buf, ULONG version)
{
    for (ULONG i = 0u; i < LX_EX_NOR_SECTOR_WORDS; ++i)
    {
        buf[i] = (version << 24u) | (0x55A000UL + i);
    }
}

/** @brief 准备干净的模拟 NOR 并向逻辑扇区 0 写入基线数据 V1。 */
static void prepare_v1_baseline(void)
{
    lx_ex_nor_sim_reset(&g_sim);
    lx_nor_flash_initialize();
    EXAMPLE_CHECK(lx_nor_flash_open_extended(&g_nor, "NOR_PWR", lx_ex_nor_sim_driver_init, &g_sim));
    EXAMPLE_CHECK(lx_nor_flash_sector_write(&g_nor, 0u, g_v1_buf));
}

/** @brief 模拟 MCU 掉电重启（不调用 close，仅恢复供电并重置 RAM 打开列表后重新 open）。 */
static void simulate_reboot_and_reopen(void)
{
    lx_ex_nor_sim_restore_power(&g_sim);
    lx_nor_flash_initialize();
    EXAMPLE_CHECK(lx_nor_flash_open_extended(&g_nor, "NOR_PWR", lx_ex_nor_sim_driver_init, &g_sim));
}

/** @brief 工作线程入口：依次注入提交前数据写中断、映射写中断与提交后旧项作废中断三种掉电场景。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    fill_version(g_v1_buf, 1u);
    fill_version(g_v2_buf, 2u);

    /* 场景 A：第 2 次底层写（正在写新扇区 V2 数据体中途）断电 -> 重开应完整回滚到旧版 V1。 */
    prepare_v1_baseline();
    lx_ex_nor_sim_arm_power_loss(&g_sim, 2u);
    EXAMPLE_CHECK_STATUS(lx_nor_flash_sector_write(&g_nor, 0u, g_v2_buf), LX_ERROR);
    EXAMPLE_ASSERT(g_sim.power_lost == 1u);

    simulate_reboot_and_reopen();
    EXAMPLE_CHECK(lx_nor_flash_sector_read(&g_nor, 0u, g_read_buf));
    EXAMPLE_ASSERT(memcmp(g_read_buf, g_v1_buf, sizeof(g_read_buf)) == 0);
    EXAMPLE_ASSERT(g_nor.lx_nor_flash_diagnostic_mapping_invalidated == 1u);
    EXAMPLE_LOG_INFO(TAG, "Case A (cut mid-data): recovered V1 intact, mapping_invalidated=%lu",
                     g_nor.lx_nor_flash_diagnostic_mapping_invalidated);
    EXAMPLE_CHECK(lx_nor_flash_close(&g_nor));

    /* 场景 B：第 5 次底层写（新映射项已写但尚未清除 MAPPING_NOT_VALID 提交位）断电 -> 回滚到 V1。
     */
    prepare_v1_baseline();
    lx_ex_nor_sim_arm_power_loss(&g_sim, 5u);
    EXAMPLE_CHECK_STATUS(lx_nor_flash_sector_write(&g_nor, 0u, g_v2_buf), LX_ERROR);
    EXAMPLE_ASSERT(g_sim.power_lost == 1u);

    simulate_reboot_and_reopen();
    EXAMPLE_CHECK(lx_nor_flash_sector_read(&g_nor, 0u, g_read_buf));
    EXAMPLE_ASSERT(memcmp(g_read_buf, g_v1_buf, sizeof(g_read_buf)) == 0);
    EXAMPLE_ASSERT(g_nor.lx_nor_flash_diagnostic_mapping_write_interrupted == 1u);
    EXAMPLE_LOG_INFO(TAG, "Case B (cut mid-map):  recovered V1 intact, map_interrupted=%lu",
                     g_nor.lx_nor_flash_diagnostic_mapping_write_interrupted);
    EXAMPLE_CHECK(lx_nor_flash_close(&g_nor));

    /* 场景 C：第 6 次底层写（V2 已提交，但尚未清除旧项 VALID 位）断电 -> 重开自动前滚至新版 V2。 */
    prepare_v1_baseline();
    lx_ex_nor_sim_arm_power_loss(&g_sim, 6u);
    EXAMPLE_CHECK_STATUS(lx_nor_flash_sector_write(&g_nor, 0u, g_v2_buf), LX_ERROR);
    EXAMPLE_ASSERT(g_sim.power_lost == 1u);

    simulate_reboot_and_reopen();
    EXAMPLE_CHECK(lx_nor_flash_sector_read(&g_nor, 0u, g_read_buf));
    EXAMPLE_ASSERT(memcmp(g_read_buf, g_v2_buf, sizeof(g_read_buf)) == 0);
    EXAMPLE_ASSERT(g_nor.lx_nor_flash_diagnostic_sector_obsoleted == 1u);
    EXAMPLE_LOG_INFO(TAG, "Case C (cut post-cmt): rolled forward V2 intact, sector_obsoleted=%lu",
                     g_nor.lx_nor_flash_diagnostic_sector_obsoleted);
    EXAMPLE_CHECK(lx_nor_flash_close(&g_nor));

    EXAMPLE_LOG_INFO(TAG, "PASS: NOR PowerLossRecovery (3 cut points) verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 LevelX NOR 并创建掉电恢复验证线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    lx_nor_flash_initialize();

    return tx_thread_create(&g_worker_thread, "lx_nor_pwr", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), LX_EX_THREAD_PRIO, LX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
