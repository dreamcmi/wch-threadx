/**
 * SPDX-License-Identifier: Apache-2.0
 * @file internal_nor.h
 * @brief CH32H417 片内 Flash 的同步块接口。仅允许 V5F 单核下独占介质的工作线程调用。
 */
#ifndef WCH_H4_INTERNAL_NOR_H
#define WCH_H4_INTERNAL_NOR_H

#include <stdint.h>

#define WCH_H4_NOR_BLOCK 4096u
#define WCH_H4_NOR_BYTES (8u * WCH_H4_NOR_BLOCK)

/** @brief 核对物理起点和逻辑容量，成功返回 1，不改写保护位。 */
int wch_h4_nor_init(uint32_t base, uint32_t bytes);
/** @brief 从逻辑字节偏移读取 4 字节对齐的数据，成功返回 1。 */
int wch_h4_nor_read(uint32_t offset, void *data, uint32_t bytes);
/** @brief 在单块内编程并回读校验，成功返回 1。 */
int wch_h4_nor_program(uint32_t offset, const void *data, uint32_t bytes);
/** @brief 按逻辑块起点擦除对应整页，成功返回 1。 */
int wch_h4_nor_erase(uint32_t offset);

#endif
