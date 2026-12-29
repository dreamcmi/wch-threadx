/**
 * SPDX-License-Identifier: Apache-2.0
 * @file fx_example_common.h
 * @brief FileX 示例公共头：统一 RAM Disk 卷封装、状态码转字符串、CRC32 校验与内存配置。
 */
#ifndef FX_EXAMPLE_COMMON_H
#define FX_EXAMPLE_COMMON_H

#include "example_common.h"
#include "fx_api.h"

/* 标准 FileX 上游 RAM Disk 驱动入口（third_party/filex/common/src/fx_ram_driver.c）。 */
VOID _fx_ram_driver(FX_MEDIA *media_ptr);

/** @brief 标准扇区字节数（512 B）。 */
#define FX_EX_SECTOR_SIZE 512u

/** @brief 标准教学 RAM Disk 扇区总数（16 × 512 B = 8 KiB，兼容 20~32 KiB 小容量 MCU）。 */
#define FX_EX_RAM_SECTORS 16u

/** @brief 标准根目录条目数（32 项 = 2 个目录扇区，兼容长文件名与多文件遍历）。 */
#define FX_EX_ROOT_ENTRIES 32u

/** @brief 根据目标芯片 RAM 自动选择 FileX 扇区缓存数量（1~2 KiB）。 */
#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 24)
#define FX_EX_CACHE_SECTORS 2u
#define FX_EX_STACK_SIZE 1536u
#else
#define FX_EX_CACHE_SECTORS 4u
#define FX_EX_STACK_SIZE 2048u
#endif

/** @brief 示例工作线程默认优先级（与 ThreadX 示例教学优先级一致）。 */
#define FX_EX_THREAD_PRIO 10u

/** @brief 静态自包含的标准 RAM Disk 卷结构（仅实例化它的示例才占用静态 RAM）。 */
typedef struct
{
    FX_MEDIA media;
    _Alignas(4) UCHAR cache[FX_EX_CACHE_SECTORS * FX_EX_SECTOR_SIZE];
    _Alignas(4) UCHAR disk[FX_EX_RAM_SECTORS * FX_EX_SECTOR_SIZE];
} FX_EX_RAM_VOLUME;

/** @brief 格式化并打开一个标准 FileX RAM Disk 卷（FAT12，1 个 FAT 表，1 扇区/簇）。
 *  @param vol 静态分配的 RAM 卷结构指针，须在卸载前保持有效。
 *  @param volume_name FAT 卷标名称（最多 11 字符）。
 *  @return FX_SUCCESS 表示格式化并打开成功，否则返回 FileX 状态码。
 *  @note 必须在 ThreadX 线程上下文调用（FileX 内部会创建并获取互斥量）。
 */
UINT fx_ex_ram_volume_format_and_open(FX_EX_RAM_VOLUME *vol, const char *volume_name);

/** @brief 仅重新打开已格式化的标准 FileX RAM Disk 卷（保留磁盘已有数据）。
 *  @param vol 已格式化过的静态 RAM 卷结构指针。
 *  @return FX_SUCCESS 或 FileX 错误码。
 */
UINT fx_ex_ram_volume_open(FX_EX_RAM_VOLUME *vol);

/** @brief 刷新并关闭标准 FileX RAM Disk 卷。
 *  @param vol 已打开的 RAM 卷结构指针。
 *  @return FX_SUCCESS 或 FileX 错误码。
 */
UINT fx_ex_ram_volume_close(FX_EX_RAM_VOLUME *vol);

/** @brief 计算字节序列的标准 IEEE 802.3 CRC-32 校验值（用于分块传输与持久化校验）。
 *  @param crc 初始或累计 CRC 值（首次传 0）。
 *  @param data 输入数据缓冲区指针。
 *  @param len 数据字节长度。
 *  @return 更新后的 32 位 CRC 校验值。
 */
ULONG fx_ex_crc32_update(ULONG crc, const void *data, size_t len);

/** @brief 将常见 FileX 状态码转换为简短可读字符串，便于日志排查。
 *  @param status FileX API 返回值。
 *  @return 静态常量状态名字符串。
 */
const char *fx_ex_status_str(UINT status);

#endif /* FX_EXAMPLE_COMMON_H */
