/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX 容错写入示例：启用 FX_ENABLE_FAULT_TOLERANT 与 fx_fault_tolerant_enable()
 * 保护关键文件更新。
 */
#include "fx_example_common.h"
#include "fx_fault_tolerant.h"

#ifndef FX_ENABLE_FAULT_TOLERANT
#error "FileX/FaultTolerance/FaultTolerantWrite requires FX_ENABLE_FAULT_TOLERANT"
#endif

#define TAG "FX_FT_WRITE"

/* 容错日志文件固定占用 3072 B（6 个 512 B 簇），须为盘面预留充足扇区；
   同时保证总静态 RAM 可在 CH32V307RC（32 KiB SRAM）上宽裕运行。 */
#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 24)
#define FT_DISK_SECTORS 16u
#else
#define FT_DISK_SECTORS 24u
#endif
#define FT_CACHE_SECTORS 2u
#define FT_ROOT_ENTRIES 16u

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];

static FX_MEDIA g_media;
static FX_FILE g_file;
static _Alignas(4) UCHAR g_cache[FT_CACHE_SECTORS * FX_EX_SECTOR_SIZE];
static _Alignas(4) UCHAR g_disk[FT_DISK_SECTORS * FX_EX_SECTOR_SIZE];
static _Alignas(4) UCHAR g_ft_scratch[FX_FAULT_TOLERANT_MINIMAL_BUFFER_SIZE];
typedef struct
{
    ULONG version;
    CHAR text[48];
    ULONG crc32;
} CONFIG_RECORD;

static CONFIG_RECORD g_v1 = {1u, "threshold=100;state=init", 0u};
static CONFIG_RECORD g_v2 = {2u, "threshold=250;state=calibrated", 0u};

/** @brief 版本号和定长配置正文一起参加校验。 */
static ULONG config_crc(const CONFIG_RECORD *rec)
{
    return fx_ex_crc32_update(0u, rec, offsetof(CONFIG_RECORD, crc32));
}

/** @brief 缺失、尚未写完和校验错误的副本不能参与选版。介质错误单独报告。 */
static UINT read_copy(CHAR *name, CONFIG_RECORD *rec)
{
    UINT status = fx_file_open(&g_media, &g_file, name, FX_OPEN_FOR_READ);
    if (status == FX_NOT_FOUND)
        return FX_FALSE;
    EXAMPLE_CHECK(status);
    if (g_file.fx_file_current_file_size != sizeof(*rec))
    {
        EXAMPLE_CHECK(fx_file_close(&g_file));
        return FX_FALSE;
    }
    ULONG actual = 0u;
    EXAMPLE_CHECK(fx_file_read(&g_file, rec, sizeof(*rec), &actual));
    EXAMPLE_CHECK(fx_file_close(&g_file));
    return actual == sizeof(*rec) && rec->version != 0u && rec->crc32 == config_crc(rec);
}

/** @brief 在更新边界刷新并重挂载，从有效副本中选择最高版本，核对保底副本仍完整。 */
static void remount_and_verify(const CONFIG_RECORD *expected)
{
    CONFIG_RECORD first;
    CONFIG_RECORD second;
    EXAMPLE_CHECK(fx_media_flush(&g_media));
    EXAMPLE_CHECK(fx_media_close(&g_media));
    EXAMPLE_CHECK(fx_media_open(&g_media, "FT_DISK", _fx_ram_driver, g_disk, g_cache,
                                (ULONG)sizeof(g_cache)));
    EXAMPLE_CHECK(fx_fault_tolerant_enable(&g_media, g_ft_scratch, (UINT)sizeof(g_ft_scratch)));
    EXAMPLE_ASSERT(g_media.fx_media_fault_tolerant_enabled == FX_TRUE);

    UINT first_valid = read_copy("PARAM_A.CFG", &first);
    UINT second_valid = read_copy("PARAM_B.CFG", &second);
    EXAMPLE_ASSERT(first_valid || second_valid);
    const CONFIG_RECORD *selected = &first;
    if (second_valid && (!first_valid || second.version > first.version))
        selected = &second;
    EXAMPLE_ASSERT(first_valid && memcmp(&first, &g_v1, sizeof(first)) == 0);
    EXAMPLE_ASSERT(second_valid == (expected == &g_v2));
    EXAMPLE_ASSERT(memcmp(selected, expected, sizeof(*selected)) == 0);
    EXAMPLE_LOG_INFO(TAG, "remount: valid A=%u B=%u selected V%lu '%s'", first_valid, second_valid,
                     selected->version, selected->text);
}

/** @brief 工作线程入口：启用事务日志，交替写配置副本，检查每个提交阶段的选版。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    ULONG free_before_ft = 0u;
    ULONG free_after_ft = 0u;

    memset(&g_media, 0, sizeof(g_media));
    memset(g_disk, 0, sizeof(g_disk));

    /* 1. 格式化并打开 RAM 盘（24 扇区 = 12 KiB，满足 3 KiB 容错日志 + 用户文件）。 */
    EXAMPLE_CHECK(fx_media_format(&g_media, _fx_ram_driver, g_disk, g_cache, (UINT)sizeof(g_cache),
                                  "WCH_FT", 1u, FT_ROOT_ENTRIES, 0u, FT_DISK_SECTORS,
                                  FX_EX_SECTOR_SIZE, 1u, 1u, 1u));
    EXAMPLE_CHECK(fx_media_open(&g_media, "FT_DISK", _fx_ram_driver, g_disk, g_cache,
                                (ULONG)sizeof(g_cache)));

    EXAMPLE_CHECK(fx_media_space_available(&g_media, &free_before_ft));

    /* 2. 启用 FileX 容错机制：首次启用将在盘上保留 3072 B 容错日志簇链并登记到引导扇区。 */
    EXAMPLE_CHECK(fx_fault_tolerant_enable(&g_media, g_ft_scratch, (UINT)sizeof(g_ft_scratch)));
    EXAMPLE_ASSERT(g_media.fx_media_fault_tolerant_enabled == FX_TRUE);

    EXAMPLE_CHECK(fx_media_space_available(&g_media, &free_after_ft));
    EXAMPLE_LOG_INFO(TAG, "FT enabled: log_clusters=%lu free_before=%lu free_after=%lu",
                     g_media.fx_media_fault_tolerant_clusters, free_before_ft, free_after_ft);
    EXAMPLE_ASSERT(free_before_ft - free_after_ft == FX_FAULT_TOLERANT_MAXIMUM_LOG_FILE_SIZE);

    /* 3. 先提交 A。后续更新只写 B，不截断当前唯一有效的副本。 */
    g_v1.crc32 = config_crc(&g_v1);
    g_v2.crc32 = config_crc(&g_v2);
    EXAMPLE_CHECK(fx_file_create(&g_media, "PARAM_A.CFG"));
    EXAMPLE_CHECK(fx_file_open(&g_media, &g_file, "PARAM_A.CFG", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_write(&g_file, &g_v1, sizeof(g_v1)));
    EXAMPLE_CHECK(fx_file_close(&g_file));
    remount_and_verify(&g_v1);

    /* 4. B 为空或只写完正文时，重开都应继续选择 A。 */
    EXAMPLE_CHECK(fx_file_create(&g_media, "PARAM_B.CFG"));
    remount_and_verify(&g_v1);
    EXAMPLE_CHECK(fx_file_open(&g_media, &g_file, "PARAM_B.CFG", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_write(&g_file, &g_v2, offsetof(CONFIG_RECORD, crc32)));
    EXAMPLE_CHECK(fx_file_close(&g_file));
    remount_and_verify(&g_v1);

    /* 5. 最后追加校验值。只有完整读回且 CRC 正确的较新版本才可取代 A。 */
    EXAMPLE_CHECK(fx_file_open(&g_media, &g_file, "PARAM_B.CFG", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_seek(&g_file, offsetof(CONFIG_RECORD, crc32)));
    EXAMPLE_CHECK(fx_file_write(&g_file, &g_v2.crc32, sizeof(g_v2.crc32)));
    EXAMPLE_CHECK(fx_file_close(&g_file));
    remount_and_verify(&g_v2);

    EXAMPLE_CHECK(fx_media_close(&g_media));
    EXAMPLE_LOG_INFO(TAG, "PASS: FaultTolerantWrite verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX 并创建容错写入示例线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    return tx_thread_create(&g_worker_thread, "fx_ft", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
