/**
 * SPDX-License-Identifier: Apache-2.0
 * @file storage.c
 * @brief CH32H417QEU6 将 FileX 和直接读写扇区的 LevelX 示例放在不同的物理页。
 */
#include "storage.h"
#include "internal_nor.h"
#include "ch32h417_flash.h"

#ifdef WCH_FILEX
#define FIRST_PAGE 104u
#else
#define FIRST_PAGE 112u
#endif

/** @brief 板级只允许挂载当前容量和用途对应的八页。 */
static int storage_init(uint32_t base, uint32_t bytes)
{
    return base == wch_board_nor.base && wch_h4_nor_init(base, bytes);
}

const WCH_NOR_DRIVER *wch_board_nor_partition(void)
{
    /* 每个物理页只映射前 4 KiB，向 LevelX 提供统一的 32 KiB 视图。 */
    static const WCH_NOR_DRIVER devices[] = {
        {FLASH_BASE + FIRST_PAGE * 4096u, WCH_H4_NOR_BYTES, WCH_H4_NOR_BLOCK, 32u, storage_init,
         wch_h4_nor_read, wch_h4_nor_program, wch_h4_nor_erase},
        {FLASH_BASE + FIRST_PAGE * 8192u, WCH_H4_NOR_BYTES, WCH_H4_NOR_BLOCK, 32u, storage_init,
         wch_h4_nor_read, wch_h4_nor_program, wch_h4_nor_erase},
    };
    return &devices[FLASH_GetCapacity() == FLASHCapacity_960K];
}
