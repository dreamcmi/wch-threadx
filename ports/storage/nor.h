/**
 * SPDX-License-Identifier: Apache-2.0
 * @file nor.h
 * @brief NOR 分区与同步驱动接口。只依赖标准整数类型。
 */
#ifndef WCH_STORAGE_NOR_H
#define WCH_STORAGE_NOR_H
#include <stdint.h>

/** @brief 分区只交给一个调用方。所有操作完成并校验后返回 1，失败返回 0。
 *  @details init 接受物理起点和长度。其余操作使用分区内的相对字节偏移，
 *           读写缓冲与长度按 4 字节对齐。一次擦除一块，擦除后读出全 FF。
 */
typedef struct
{
    uint32_t base;
    uint32_t bytes;
    uint32_t erase_bytes;
    uint32_t sectors; /**< 为文件系统提供的逻辑扇区数，须留出回收空间。 */
    int (*init)(uint32_t base, uint32_t bytes);
    int (*read)(uint32_t offset, void *data, uint32_t bytes);
    int (*program)(uint32_t offset, const void *data, uint32_t bytes);
    int (*erase)(uint32_t offset);
} WCH_NOR_DRIVER;
#endif
