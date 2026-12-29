/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX RAM Disk 完整示例：演示建卷、写入多文件、卸载、检查 FAT 引导签名与重挂载读回校验。
 */
#include "fx_example_common.h"

#define TAG "FX_RAMDISK"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];
static FX_EX_RAM_VOLUME g_vol;
static FX_FILE g_file;
static UCHAR g_buf[256];

/** @brief 工作线程入口：完整走通格式化、多文件写入、卸载、保留盘面重挂载与 CRC 回读校验。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    static const CHAR k_info[] = "target=WCH_RISCV;storage=RAM_DISK;fs=FAT12";
    const ULONG info_len = (ULONG)(sizeof(k_info) - 1u);
    ULONG write_crc = 0u;
    ULONG read_crc = 0u;
    ULONG actual = 0u;

    /* 1. 首次格式化并打开 RAM Disk。 */
    EXAMPLE_CHECK(fx_ex_ram_volume_format_and_open(&g_vol, "WCH_RAM"));

    /* 写入文本信息文件。 */
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "INFO.TXT"));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "INFO.TXT", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_write(&g_file, (VOID *)(uintptr_t)k_info, info_len));
    EXAMPLE_CHECK(fx_file_close(&g_file));

    /* 写入 256 B 二进制测试数据并记录 CRC-32。 */
    for (UINT i = 0u; i < sizeof(g_buf); ++i)
    {
        g_buf[i] = (UCHAR)((i * 5u + 0x11u) & 0xFFu);
    }
    write_crc = fx_ex_crc32_update(0u, g_buf, sizeof(g_buf));
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "DATA.BIN"));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "DATA.BIN", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_write(&g_file, g_buf, (ULONG)sizeof(g_buf)));
    EXAMPLE_CHECK(fx_file_close(&g_file));

    /* 2. 刷新并卸载介质。 */
    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    /* 检查 RAM 盘首扇区（MBR/BPB）末尾 0x55 0xAA 有效引导签名。 */
    EXAMPLE_ASSERT(g_vol.disk[FX_SIG_OFFSET] == FX_SIG_BYTE_1);
    EXAMPLE_ASSERT(g_vol.disk[FX_SIG_OFFSET + 1u] == FX_SIG_BYTE_2);
    EXAMPLE_LOG_INFO(TAG, "unmounted RAM disk, boot signature=0x%02x%02x",
                     g_vol.disk[FX_SIG_OFFSET], g_vol.disk[FX_SIG_OFFSET + 1u]);

    /* 3. 不重新格式化，直接重新挂载并校验全部文件内容。 */
    EXAMPLE_CHECK(fx_ex_ram_volume_open(&g_vol));

    memset(g_buf, 0, sizeof(g_buf));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "INFO.TXT", FX_OPEN_FOR_READ));
    EXAMPLE_CHECK(fx_file_read(&g_file, g_buf, info_len, &actual));
    EXAMPLE_CHECK(fx_file_close(&g_file));
    EXAMPLE_ASSERT(actual == info_len && memcmp(g_buf, k_info, info_len) == 0);
    g_buf[actual] = '\0';
    EXAMPLE_LOG_INFO(TAG, "remount INFO.TXT='%s'", (const char *)g_buf);

    memset(g_buf, 0, sizeof(g_buf));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "DATA.BIN", FX_OPEN_FOR_READ));
    EXAMPLE_CHECK(fx_file_read(&g_file, g_buf, (ULONG)sizeof(g_buf), &actual));
    EXAMPLE_CHECK(fx_file_close(&g_file));
    EXAMPLE_ASSERT(actual == (ULONG)sizeof(g_buf));
    read_crc = fx_ex_crc32_update(0u, g_buf, actual);
    EXAMPLE_ASSERT(read_crc == write_crc);
    EXAMPLE_LOG_INFO(TAG, "remount DATA.BIN (%lu B) crc32=0x%08lx (MATCH)", actual, read_crc);

    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: RamDisk full persistence cycle verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX 并创建 RAM Disk 示例线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    return tx_thread_create(&g_worker_thread, "fx_ramdisk", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
