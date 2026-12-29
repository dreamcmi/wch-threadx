/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief LevelX WCH 真实 NOR 硬件驱动适配示例：通过 wch_lx_open() 与板级 wch_board_nor
 * 直接读写逻辑扇区。
 */
#include "lx_example_common.h"
#include "lx_wch_nor.h"
#include "storage.h"

#define TAG "LX_NOR_HW"
#define SECTOR_MAGIC 0x4C584857UL /* "LXHW" */

typedef struct
{
    ULONG magic;
    ULONG boot_count;
    ULONG checksum;
    ULONG reserved[LX_NOR_SECTOR_SIZE - 3u];
} HW_SECTOR_RECORD;

_Static_assert(sizeof(HW_SECTOR_RECORD) == WCH_NOR_SECTOR_BYTES, "record size must equal 512 B");

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[LX_EX_STACK_SIZE];
static WCH_LX_NOR g_wch_nor;
static HW_SECTOR_RECORD g_write_sec;
static HW_SECTOR_RECORD g_read_sec;
static WCH_NOR_DRIVER g_driver;
static UINT g_fresh;

/** @brief 仅允许已确认全空白的分区在打开阶段初始化映射。
 *  @details 旧块的有效扇区耗尽后，LevelX 查找映射时会再次清零其最大扇区号。
 *           只读阶段仅接受已为目标值的单字请求，通过读回比对完成，不能编程。
 */
static int initial_program(uint32_t offset, const void *data, uint32_t bytes)
{
    if (g_fresh != 0u)
        return wch_board_nor.program(offset, data, bytes);
    ULONG old;
    return bytes == sizeof(old) && wch_board_nor.read(offset, &old, sizeof(old)) &&
           memcmp(data, &old, sizeof(old)) == 0;
}

/** @brief 检查已有卷期间禁止 LevelX 回收或修复物理块。 */
static int initial_erase(uint32_t offset)
{
    return g_fresh != 0u && wch_board_nor.erase(offset);
}

/** @brief 计算记录简易校验和。 */
static ULONG calc_record_sum(const HW_SECTOR_RECORD *rec)
{
    return (rec->magic ^ (rec->boot_count * 0x9E3779B9UL) ^ 0x5AA5F00FUL);
}

/** @brief 工作线程入口：打开板级真实 NOR 驱动，首次建标或读回递增掉电计数，校验后安全关闭。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    memset(&g_wch_nor, 0, sizeof(g_wch_nor));
    EXAMPLE_LOG_INFO(TAG, "opening WCH hardware NOR: base=0x%08lx bytes=%lu erase=%lu sectors=%lu",
                     (ULONG)wch_board_nor.base, (ULONG)wch_board_nor.bytes,
                     (ULONG)wch_board_nor.erase_bytes, (ULONG)wch_board_nor.sectors);

    /* wch_lx_open 先验空，再调用 LevelX。旧卷在打开和首次读时都可能发生映射写入。 */
    g_driver = wch_board_nor;
    g_driver.program = initial_program;
    g_driver.erase = initial_erase;
    g_fresh = 0u;
    EXAMPLE_CHECK(wch_lx_open(&g_wch_nor, &g_driver, &g_fresh));
    EXAMPLE_ASSERT(g_wch_nor.error == 0u);
    EXAMPLE_LOG_INFO(TAG, "wch_lx_open OK: fresh=%u blocks=%lu free_sec=%lu", g_fresh,
                     g_wch_nor.flash.lx_nor_flash_total_blocks,
                     g_wch_nor.flash.lx_nor_flash_free_physical_sectors);

    ULONG next_count = 1u;
    if (g_fresh == 0u)
    {
        memset(&g_read_sec, 0, sizeof(g_read_sec));
        EXAMPLE_CHECK(lx_nor_flash_sector_read(&g_wch_nor.flash, 0u, &g_read_sec));
        EXAMPLE_ASSERT(g_wch_nor.error == 0u);
        EXAMPLE_ASSERT(g_read_sec.magic == SECTOR_MAGIC);
        EXAMPLE_ASSERT(g_read_sec.checksum == calc_record_sum(&g_read_sec));
        for (UINT i = 0u; i < LX_NOR_SECTOR_SIZE - 3u; ++i)
        {
            EXAMPLE_ASSERT(g_read_sec.reserved[i] == LX_ALL_ONES);
        }
        EXAMPLE_ASSERT(g_read_sec.boot_count != UINT32_MAX);
        next_count = g_read_sec.boot_count + 1u;
        EXAMPLE_LOG_INFO(TAG, "loaded existing sector 0: prev boot_count=%lu",
                         g_read_sec.boot_count);
    }

    /* 只有空白卷或完整的本例旧记录才可恢复正常写入。 */
    g_driver = wch_board_nor;
    memset(&g_write_sec, 0xFF, sizeof(g_write_sec));
    g_write_sec.magic = SECTOR_MAGIC;
    g_write_sec.boot_count = next_count;
    g_write_sec.checksum = calc_record_sum(&g_write_sec);
    EXAMPLE_CHECK(lx_nor_flash_sector_write(&g_wch_nor.flash, 0u, &g_write_sec));

    /* 首次在空白分区建卷时登记卷标识，下次复位将识别为已有卷（fresh == 0）。 */
    if (g_fresh != 0u)
    {
        EXAMPLE_CHECK(wch_lx_mark(&g_wch_nor));
        EXAMPLE_LOG_INFO(TAG, "stamped fresh WCH LevelX NOR volume signature");
    }

    /* 回读校验逻辑扇区 0 与错误标志。 */
    memset(&g_read_sec, 0, sizeof(g_read_sec));
    EXAMPLE_CHECK(lx_nor_flash_sector_read(&g_wch_nor.flash, 0u, &g_read_sec));
    EXAMPLE_ASSERT(g_wch_nor.error == 0u);
    EXAMPLE_ASSERT(memcmp(&g_read_sec, &g_write_sec, sizeof(g_read_sec)) == 0);
    EXAMPLE_LOG_INFO(TAG, "verified hardware NOR sector 0: boot_count=%lu", g_read_sec.boot_count);

    EXAMPLE_CHECK(lx_nor_flash_close(&g_wch_nor.flash));
    EXAMPLE_LOG_INFO(TAG, "PASS: WCH NOR DriverAdapter verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 LevelX NOR 并创建硬件驱动适配示例线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    lx_nor_flash_initialize();

    return tx_thread_create(&g_worker_thread, "lx_nor_hw", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), LX_EX_THREAD_PRIO, LX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
