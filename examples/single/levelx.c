/**
 * SPDX-License-Identifier: Apache-2.0
 * @file levelx.c
 * @brief 上电时更新一次持久计数，关闭 FileX 和 LevelX 后重新挂载并核对。
 */
#ifdef WCH_LEVELX
#include "../example.h"
#include "fx_wch_nor.h"
#include "storage.h"

static TX_THREAD worker;
static _Alignas(16) UCHAR stack[4096];
static _Alignas(4) UCHAR cache[FX_MAX_SECTOR_CACHE * 512];
static WCH_NOR_VOLUME volume;
static FX_FILE file;
static CHAR path[] = "COUNT.BIN";
volatile ULONG example_count;

/** @brief 文件长度和实际读取长度都必须等于一个计数值的长度。 */
static ULONG read_count(void)
{
    ULONG count = 0, actual = 0;
    example_check(fx_file_open(&volume.media, &file, path, FX_OPEN_FOR_READ));
    if (file.fx_file_current_file_size == sizeof(count))
        example_check(fx_file_read(&file, &count, sizeof(count), &actual));
    example_check(fx_file_close(&file));
    if (actual != sizeof(count))
        wch_panic_detail(WCH_FAULT_APP_API, FX_FILE_CORRUPT);
    return count;
}

/** @brief 首次创建文件，后续从头覆盖。每次启动只写一次，减少擦写。 */
static void update_count(ULONG input)
{
    (void)input;
    example_check(wch_nor_mount(&volume, &wch_board_nor, cache, sizeof(cache)));
    UINT status = fx_file_create(&volume.media, path);
    ULONG count = 1;
    if (status == FX_ALREADY_CREATED)
        count += read_count();
    else
        example_check(status);

    example_check(fx_file_open(&volume.media, &file, path, FX_OPEN_FOR_WRITE));
    example_check(fx_file_seek(&file, 0));
    example_check(fx_file_write(&file, &count, sizeof(count)));
    example_check(fx_file_close(&file));
    example_check(wch_nor_unmount(&volume));

    example_check(wch_nor_mount(&volume, &wch_board_nor, cache, sizeof(cache)));
    ULONG saved = read_count();
    example_check(wch_nor_unmount(&volume));
    if (saved != count)
        wch_panic_detail(WCH_FAULT_APP_API, FX_FILE_CORRUPT);
    example_count = saved;
}

/** @brief 初始化两个组件并创建唯一的存储线程。
 *  @param first_unused_memory 本例使用静态内存。
 */
void tx_application_define(void *first_unused_memory)
{
    (void)first_unused_memory;
    example_init();
    fx_system_initialize();
    example_check(lx_nor_flash_initialize());
    example_check(tx_thread_create(&worker, "NOR", update_count, 0, stack, sizeof(stack), 5, 5,
                                   TX_NO_TIME_SLICE, TX_AUTO_START));
}
#endif
