/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief LevelX NOR 初始化、打开、关闭与重新格式化示例（基于 RAM 模拟 NOR 后端）。
 */
#include "lx_example_common.h"

#define TAG "LX_NOR_INIT"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[LX_EX_STACK_SIZE];
static LX_NOR_FLASH g_nor;
static LX_EX_NOR_SIM g_sim;

/** @brief 工作线程入口：演示全擦除首次打开、关闭、免格式化重开以及显式 lx_nor_flash_format()。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    /* 1. 全空白 NOR 首次打开：LevelX 自动初始化每块头部的擦除计数与空闲位图。 */
    lx_ex_nor_sim_reset(&g_sim);
    EXAMPLE_CHECK(
        lx_nor_flash_open_extended(&g_nor, "NOR_DEMO", lx_ex_nor_sim_driver_init, &g_sim));
    EXAMPLE_ASSERT(g_nor.lx_nor_flash_state == LX_NOR_FLASH_OPENED);
    EXAMPLE_ASSERT(g_nor.lx_nor_flash_diagnostic_initial_format == LX_TRUE);

    EXAMPLE_LOG_INFO(TAG, "first open: blocks=%lu sec/blk=%lu free_sec=%lu min_erase=%lu",
                     g_nor.lx_nor_flash_total_blocks, g_nor.lx_nor_flash_physical_sectors_per_block,
                     g_nor.lx_nor_flash_free_physical_sectors,
                     g_nor.lx_nor_flash_minimum_erase_count);

    /* 2. 关闭后免擦除重开：LevelX 识别既有头结构，不触发初始格式化。 */
    EXAMPLE_CHECK(lx_nor_flash_close(&g_nor));
    EXAMPLE_ASSERT(g_nor.lx_nor_flash_state == LX_NOR_FLASH_CLOSED);

    EXAMPLE_CHECK(
        lx_nor_flash_open_extended(&g_nor, "NOR_DEMO", lx_ex_nor_sim_driver_init, &g_sim));
    EXAMPLE_ASSERT(g_nor.lx_nor_flash_diagnostic_initial_format == LX_FALSE);
    EXAMPLE_LOG_INFO(TAG, "reopen existing NOR: initial_format=%lu free_sec=%lu",
                     g_nor.lx_nor_flash_diagnostic_initial_format,
                     g_nor.lx_nor_flash_free_physical_sectors);
    EXAMPLE_CHECK(lx_nor_flash_close(&g_nor));

    /* 3. 调用 lx_nor_flash_format() 主动擦除所有非空块并重建全新 NOR 介质，再重新打开校验。 */
    EXAMPLE_CHECK(lx_nor_flash_format(&g_nor, "NOR_DEMO", lx_ex_nor_sim_driver_init, &g_sim));
    EXAMPLE_CHECK(
        lx_nor_flash_open_extended(&g_nor, "NOR_DEMO", lx_ex_nor_sim_driver_init, &g_sim));
    EXAMPLE_ASSERT(g_nor.lx_nor_flash_free_physical_sectors ==
                   g_nor.lx_nor_flash_total_physical_sectors);
    EXAMPLE_LOG_INFO(TAG, "after lx_nor_flash_format(): erase_calls=%lu free_sec=%lu",
                     g_sim.erase_calls, g_nor.lx_nor_flash_free_physical_sectors);

    EXAMPLE_CHECK(lx_nor_flash_close(&g_nor));
    EXAMPLE_LOG_INFO(TAG, "PASS: NOR InitFormat verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 LevelX NOR 子系统并创建工作线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    lx_nor_flash_initialize();

    return tx_thread_create(&g_worker_thread, "lx_nor_init", worker_thread_entry, 0u,
                            g_worker_stack, sizeof(g_worker_stack), LX_EX_THREAD_PRIO,
                            LX_EX_THREAD_PRIO, TX_NO_TIME_SLICE, TX_AUTO_START);
}
