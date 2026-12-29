/**
 * SPDX-License-Identifier: Apache-2.0
 * @file internal_nor.h
 * @brief CH32V307RC 的 LevelX 片内卷。驱动独占 Flash 控制器，由存储线程串行调用。
 */
#ifndef WCH_V30X_INTERNAL_NOR_H
#define WCH_V30X_INTERNAL_NOR_H

#include <stdint.h>

/** 每个物理块缓存 48 B 的块头，最多容纳 8 个 4 KiB 块。 */
#define WCH_INTERNAL_NOR_MAX_BYTES (32u * 1024u)

/** @brief 首次擦写或回读错误的现场，地址为物理地址，数值均为片内原始值。 */
typedef struct
{
    uint32_t address;
    uint32_t status;
    uint32_t expected;
    uint32_t actual;
    uint32_t result;
} wch_internal_nor_failure;

extern volatile wch_internal_nor_failure wch_internal_nor_fault;

/** @brief 清空块头缓存，核对芯片、288 KiB 零等待区、访问时钟和写保护。不修改选项字。
 *  @param base 分区物理首地址，按 4 KiB 对齐，位于程序镜像之后且不低于 0x08020000。
 *  @param bytes 分区大小，4 KiB 的正整数倍，最多 32 KiB，末端不超过 0x08048000。
 *  @note 存储线程独占分区。若其他固件修改过介质，重新挂载前必须再初始化。
 *  @return 可访问返回 1，配置不符返回 0 并停用原分区。
 */
int wch_internal_nor_init(uint32_t base, uint32_t bytes);

/** @brief 按 LevelX 格式读出逻辑数据。首次访问某块的块头时扫描日志，后续复用缓存。
 *  @param offset 分区内字节偏移，4 字节对齐。
 *  @param data 接收缓冲区，4 字节对齐。
 *  @param bytes 非零字节数，4 的倍数。
 *  @return 成功返回 1，参数或块头无效返回 0。
 */
int wch_internal_nor_read(uint32_t offset, void *data, uint32_t bytes);

/** @brief 同步追加 LevelX 块头更新或写入空白数据区，写后回读。
 *  @param offset 分区内字节偏移，4 字节对齐。
 *  @param data 源缓冲区，4 字节对齐，返回前须保持有效。
 *  @param bytes 非零字节数，4 的倍数。一次写限同一块的块头或数据区。
 *  @return 成功返回 1，越界、非法改写、记录用完或硬件失败返回 0。
 */
int wch_internal_nor_program(uint32_t offset, const void *data, uint32_t bytes);

/** @brief 同步擦除并检查整个 4 KiB 块。
 *  @param offset 分区内字节偏移，4 KiB 对齐。
 *  @return 成功返回 1，参数或硬件错误返回 0。
 */
int wch_internal_nor_erase(uint32_t offset);

#endif
