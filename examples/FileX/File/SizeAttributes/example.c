/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief FileX 文件大小与属性管理示例：演示属性读写、只读保护拦截与解除保护后写入。
 */
#include "fx_example_common.h"

#define TAG "FX_ATTR"

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[FX_EX_STACK_SIZE];
static FX_EX_RAM_VOLUME g_vol;
static FX_FILE g_file;

/** @brief 工作线程入口：查询文件大小与属性，演示 FX_READ_ONLY 拦截写打开及解除属性后恢复写入。
 *  @param thread_input 线程入口参数（未使用）。
 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    static const CHAR k_cfg[] = "baud=115200;mode=normal";
    static const CHAR k_ext[] = ";crc=ok";
    UINT attrs = 0u;
    ULONG size = 0u;

    EXAMPLE_CHECK(fx_ex_ram_volume_format_and_open(&g_vol, "WCH_ATTR"));

    /* 1. 创建配置文件并写入初始内容。 */
    EXAMPLE_CHECK(fx_file_create(&g_vol.media, "CONFIG.INI"));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "CONFIG.INI", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_write(&g_file, (VOID *)(uintptr_t)k_cfg, (ULONG)(sizeof(k_cfg) - 1u)));
    EXAMPLE_CHECK(fx_file_close(&g_file));

    /* 2. 查询初始属性与字节大小。 */
    EXAMPLE_CHECK(fx_directory_information_get(&g_vol.media, "CONFIG.INI", &attrs, &size, FX_NULL,
                                               FX_NULL, FX_NULL, FX_NULL, FX_NULL, FX_NULL));
    EXAMPLE_ASSERT(size == (ULONG)(sizeof(k_cfg) - 1u));
    EXAMPLE_LOG_INFO(TAG, "initial: size=%lu attr=0x%02x", size, attrs);

    /* 3. 设置只读 + 隐藏 + 归档属性，并验证回读一致。 */
    const UINT locked_attrs = FX_READ_ONLY | FX_HIDDEN | FX_ARCHIVE;
    EXAMPLE_CHECK(fx_file_attributes_set(&g_vol.media, "CONFIG.INI", locked_attrs));
    EXAMPLE_CHECK(fx_file_attributes_read(&g_vol.media, "CONFIG.INI", &attrs));
    EXAMPLE_ASSERT(attrs == locked_attrs);
    EXAMPLE_LOG_INFO(TAG, "locked attr=0x%02x (RO|HID|ARC)", attrs);

    /* 4. 对只读文件发起写打开，应返回 FX_ACCESS_ERROR；只读打开仍允许。 */
    EXAMPLE_CHECK_STATUS(fx_file_open(&g_vol.media, &g_file, "CONFIG.INI", FX_OPEN_FOR_WRITE),
                         FX_ACCESS_ERROR);
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "CONFIG.INI", FX_OPEN_FOR_READ));
    EXAMPLE_ASSERT(g_file.fx_file_current_file_size == (ULONG64)size);
    EXAMPLE_CHECK(fx_file_close(&g_file));

    /* 5. 清除只读属性，验证恢复可写且文件大小增长。 */
    EXAMPLE_CHECK(fx_file_attributes_set(&g_vol.media, "CONFIG.INI", FX_ARCHIVE));
    EXAMPLE_CHECK(fx_file_open(&g_vol.media, &g_file, "CONFIG.INI", FX_OPEN_FOR_WRITE));
    EXAMPLE_CHECK(fx_file_write(&g_file, (VOID *)(uintptr_t)k_ext, (ULONG)(sizeof(k_ext) - 1u)));
    EXAMPLE_CHECK(fx_file_close(&g_file));

    EXAMPLE_CHECK(fx_directory_information_get(&g_vol.media, "CONFIG.INI", &attrs, &size, FX_NULL,
                                               FX_NULL, FX_NULL, FX_NULL, FX_NULL, FX_NULL));
    EXAMPLE_ASSERT(size == (ULONG)(sizeof(k_cfg) - 1u + sizeof(k_ext) - 1u));
    EXAMPLE_LOG_INFO(TAG, "unlocked & appended: size=%lu attr=0x%02x", size, attrs);

    EXAMPLE_CHECK(fx_ex_ram_volume_close(&g_vol));
    EXAMPLE_LOG_INFO(TAG, "PASS: SizeAttributes verified");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        EXAMPLE_CHECK(tx_thread_sleep(example_ms_to_ticks(1000u)));
    }
}

/** @brief 初始化 FileX 并创建文件属性示例线程。
 *  @return TX_SUCCESS 表示初始化成功。
 */
UINT example_init(void)
{
    fx_system_initialize();

    return tx_thread_create(&g_worker_thread, "fx_attr", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), FX_EX_THREAD_PRIO, FX_EX_THREAD_PRIO,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
