/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX FAT 格式化与卷标校验示例：演示格式化参数、卷标读取与运行期修改。
 */
#include "fx_example_common.h"

#define TAG "FX_FORMAT"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];
static FX_EX_RAM_VOLUME g_vol;

/** @brief 工作线程入口：格式化 FAT12 RAM 盘，校验引导扇区与根目录卷标并修改卷标。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    CHAR volume_name[16];

    memset(&g_vol, 0, sizeof(g_vol));

    /* 显式调用 fx_media_format()：16 扇区 × 512 B、1 个 FAT 表、32 个根目录项、1 扇区/簇。 */
    EXAMPLE_CHECK(fx_media_format(&g_vol.media, _fx_ram_driver, g_vol.disk, g_vol.cache,
                                  (UINT)sizeof(g_vol.cache), "WCH_VOL01", 1u, FX_EX_ROOT_ENTRIES,
                                  0u, FX_EX_RAM_SECTORS, FX_EX_SECTOR_SIZE, 1u, 1u, 1u));

    EXAMPLE_CHECK(fx_ex_ram_volume_open(&g_vol));
    EXAMPLE_ASSERT(g_vol.media.fx_media_12_bit_FAT == FX_TRUE);

    /* 从引导扇区读取格式化写入的原始卷标。 */
    memset(volume_name, 0, sizeof(volume_name));
    EXAMPLE_CHECK(fx_media_volume_get_extended(&g_vol.media, volume_name, (UINT)sizeof(volume_name),
                                               FX_BOOT_SECTOR));
    EXAMPLE_LOG_INFO(TAG, "boot volume label='%s' fat12=%u clusters=%lu", volume_name,
                     g_vol.media.fx_media_12_bit_FAT, g_vol.media.fx_media_total_clusters);
    EXAMPLE_ASSERT(strcmp(volume_name, "WCH_VOL01") == 0);

    /* 通过 fx_media_volume_set() 写入根目录卷标项并回读验证。 */
    EXAMPLE_CHECK(fx_media_volume_set(&g_vol.media, "WCH_NEW02"));
    memset(volume_name, 0, sizeof(volume_name));
    EXAMPLE_CHECK(fx_media_volume_get_extended(&g_vol.media, volume_name, (UINT)sizeof(volume_name),
                                               FX_DIRECTORY_SECTOR));
    EXAMPLE_LOG_INFO(TAG, "dir volume label='%s'", volume_name);
    EXAMPLE_ASSERT(strcmp(volume_name, "WCH_NEW02") == 0);

    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: Format and volume label verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX 并启动格式化演示线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    return tx_thread_create(&g_worker_thread, "fx_format", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
