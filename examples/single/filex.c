/**
 * SPDX-License-Identifier: Apache-2.0
 * @file filex.c
 * @brief 单核 FileX RAM 盘。每轮覆盖写入计数，卸载并重新挂载后读回。
 */
/* 兼容把整个示例目录加入编译的旧 MRS3 工程。 */
#if defined(WCH_FILEX) && !defined(WCH_LEVELX)
#include "../example.h"
#include "fx_api.h"

/* FileX 官方样例直接声明 common/src/fx_ram_driver.c 提供的驱动入口。 */
VOID _fx_ram_driver(FX_MEDIA *media_ptr);

enum
{
    SECTOR_SIZE = 512,
    /* 20 KiB RAM 的单核目标缩小磁盘，保留同样的线程栈和扇区缓存。 */
    SECTOR_COUNT = WCH_RAM_KB == 20 ? 8 : 16
};

static TX_THREAD worker;
static _Alignas(16) UCHAR worker_stack[4096];
static FX_MEDIA media;
static FX_FILE file;
static _Alignas(4) UCHAR ram_disk[SECTOR_COUNT * SECTOR_SIZE];
static _Alignas(4) UCHAR cache[FX_MAX_SECTOR_CACHE * SECTOR_SIZE];
static CHAR file_path[] = "LOG/COUNT.BIN";

/** @brief 只在重挂载后成功读回时更新，调试器可直接观察。 */
volatile ULONG example_count;

/** @brief 打开现有卷，RAM 盘与扇区缓存使用独立的静态存储区。 */
static void mount_disk(void)
{
    example_check(fx_media_open(&media, "RAM", _fx_ram_driver, ram_disk, cache, sizeof(cache)));
}

/** @brief 在普通线程中访问 FileX。仅启动时格式化，后续挂载保留卷内容。 */
static void worker_entry(ULONG input)
{
    (void)input;
    /* 一张 FAT，根目录 16 项，无隐藏扇区，每簇一个扇区。 */
    example_check(fx_media_format(&media, _fx_ram_driver, ram_disk, cache, sizeof(cache), "WCHRAM",
                                  1, 16, 0, SECTOR_COUNT, SECTOR_SIZE, 1, 1, 1));
    mount_disk();
    example_check(fx_directory_create(&media, "LOG"));
    example_check(fx_file_create(&media, file_path));

    for (ULONG value = 1;; ++value)
    {
        /* FileX 以写方式打开时指向文件末尾，先回到开头，避免计数文件不断增长。 */
        example_check(fx_file_open(&media, &file, file_path, FX_OPEN_FOR_WRITE));
        example_check(fx_file_seek(&file, 0));
        example_check(fx_file_write(&file, &value, sizeof(value)));
        example_check(fx_file_close(&file));
        example_check(fx_media_close(&media));

        mount_disk();
        ULONG actual = 0, saved = 0;
        example_check(fx_file_open(&media, &file, file_path, FX_OPEN_FOR_READ));
        /* 只读 4 字节无法发现文件尾部多出的数据。长度不符时跳过读取，先关文件再报错。 */
        if (file.fx_file_current_file_size == sizeof(saved))
            example_check(fx_file_read(&file, &saved, sizeof(saved), &actual));
        example_check(fx_file_close(&file));
        if (actual != sizeof(saved) || saved != value)
            wch_panic_detail(WCH_FAULT_APP_API, FX_FILE_CORRUPT);
        example_count = saved;
        example_check(tx_thread_sleep(TX_TIMER_TICKS_PER_SECOND));
    }
}

/** @brief 初始化一次 FileX，创建唯一访问 RAM 盘的线程。
 *  @param first_unused_memory 内核空闲区首地址。本例使用静态内存。
 */
void tx_application_define(void *first_unused_memory)
{
    (void)first_unused_memory;
    example_init();
    fx_system_initialize();
    example_check(tx_thread_create(&worker, "FileX", worker_entry, 0, worker_stack,
                                   sizeof(worker_stack), 5, 5, TX_NO_TIME_SLICE, TX_AUTO_START));
}
#endif
