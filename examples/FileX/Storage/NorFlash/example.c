/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief 通过 FileX 与 LevelX 在 H417 片内或 V307RC 片内、SPI NOR 上持久化计数。
 * @details 创建计数文件前区分文件缺失与读取错误。
 */
#include "fx_example_common.h"
#include "fx_wch_nor.h"
#include "storage.h"

#define TAG "FX_NOR_HW"
#define BOOT_RECORD_MAGIC 0x4E4F5246UL /* "NORF" */

typedef struct
{
    ULONG magic;
    ULONG boot_count;
    ULONG crc32;
} NOR_BOOT_RECORD;

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];

static WCH_NOR_VOLUME g_nor_vol;
static FX_FILE g_file;
static _Alignas(4) UCHAR g_nor_cache[2u * WCH_NOR_SECTOR_BYTES];

/** @brief 工作线程入口：挂载真实 NOR 卷，读取/递增掉电持久化的启动计数并安全卸载。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    NOR_BOOT_RECORD rec;
    NOR_BOOT_RECORD verify_rec;
    ULONG actual = 0u;

    memset(&g_nor_vol, 0, sizeof(g_nor_vol));
    EXAMPLE_LOG_INFO(TAG, "mounting WCH NOR base=0x%08lx bytes=%lu sectors=%lu",
                     (ULONG)wch_board_nor.base, (ULONG)wch_board_nor.bytes,
                     (ULONG)wch_board_nor.sectors);

    /* wch_nor_mount() 会自动识别已有卷或对全空白分区首次建立 FAT12 + 卷标识。 */
    EXAMPLE_CHECK(
        wch_nor_mount(&g_nor_vol, &wch_board_nor, g_nor_cache, (ULONG)sizeof(g_nor_cache)));

    /* 只在文件不存在时初始化。已有记录损坏时保留原件，禁止回写。 */
    memset(&rec, 0, sizeof(rec));
    UINT status = fx_file_open(&g_nor_vol.media, &g_file, "BOOTCNT.BIN", FX_OPEN_FOR_READ);
    if (status == FX_SUCCESS)
    {
        ULONG64 size = g_file.fx_file_current_file_size;
        UINT read_st = fx_file_read(&g_file, &rec, (ULONG)sizeof(rec), &actual);
        EXAMPLE_CHECK(fx_file_close(&g_file));
        EXAMPLE_CHECK(read_st);
        EXAMPLE_ASSERT(size == sizeof(rec) && actual == sizeof(rec));
        EXAMPLE_ASSERT(rec.magic == BOOT_RECORD_MAGIC);
        EXAMPLE_ASSERT(rec.crc32 == fx_ex_crc32_update(0u, &rec, offsetof(NOR_BOOT_RECORD, crc32)));
        EXAMPLE_ASSERT(rec.boot_count != UINT32_MAX);
    }
    else
    {
        EXAMPLE_CHECK_STATUS(status, FX_NOT_FOUND);
        EXAMPLE_CHECK(fx_file_create(&g_nor_vol.media, "BOOTCNT.BIN"));
        rec.boot_count = 0u;
    }

    /* 递增计数并落盘，本轮读回后可再通过复位验证跨启动持久化。 */
    rec.magic = BOOT_RECORD_MAGIC;
    rec.boot_count++;
    rec.crc32 = fx_ex_crc32_update(0u, &rec, offsetof(NOR_BOOT_RECORD, crc32));

    EXAMPLE_CHECK(fx_file_open(&g_nor_vol.media, &g_file, "BOOTCNT.BIN", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_seek(&g_file, 0u));
    EXAMPLE_CHECK(fx_file_write(&g_file, &rec, (ULONG)sizeof(rec)));
    EXAMPLE_CHECK(fx_file_close(&g_file));
    EXAMPLE_CHECK(fx_media_flush(&g_nor_vol.media));

    /* 读回核验。 */
    memset(&verify_rec, 0, sizeof(verify_rec));
    EXAMPLE_CHECK(fx_file_open(&g_nor_vol.media, &g_file, "BOOTCNT.BIN", FX_OPEN_FOR_READ));
    EXAMPLE_CHECK(fx_file_read(&g_file, &verify_rec, (ULONG)sizeof(verify_rec), &actual));
    EXAMPLE_CHECK(fx_file_close(&g_file));
    EXAMPLE_ASSERT(actual == (ULONG)sizeof(verify_rec));
    EXAMPLE_ASSERT(memcmp(&verify_rec, &rec, sizeof(rec)) == 0);
    EXAMPLE_LOG_INFO(TAG, "BOOTCNT.BIN persisted: boot_count=%lu crc=0x%08lx",
                     verify_rec.boot_count, verify_rec.crc32);

    /* 先关 FileX 再关 LevelX，释放真实 NOR 介质。 */
    EXAMPLE_CHECK(wch_nor_unmount(&g_nor_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: WCH hardware NOR FileX verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX、LevelX NOR 并创建真实 NOR 持久化工作线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();
    lx_nor_flash_initialize();

    return tx_thread_create(&g_worker_thread, "fx_nor_hw", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
