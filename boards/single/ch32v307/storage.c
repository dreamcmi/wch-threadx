/**
 * SPDX-License-Identifier: Apache-2.0
 * @file storage.c
 * @brief CH32V307RC 开发板的物理分区、逻辑容量和驱动绑定。
 */
#include "storage.h"

#if defined(WCH_LEVELX_INTERNAL) && !defined(WCH_LEVELX_SPI)
#include "ch32v30x/internal_nor.h"

/* 仅在 288 KiB 零等待区的配置下占用末尾 32 KiB。 */
const WCH_NOR_DRIVER wch_board_nor = {
    .base = 0x08040000u,
    .bytes = 32u * 1024u,
    .erase_bytes = 4096u,
    .sectors = 32,
    .init = wch_internal_nor_init,
    .read = wch_internal_nor_read,
    .program = wch_internal_nor_program,
    .erase = wch_internal_nor_erase,
};
#elif defined(WCH_LEVELX_SPI) && !defined(WCH_LEVELX_INTERNAL)
#include "storage/spi_nor.h"

extern const wch_spi_bus wch_board_spi_bus;

static int start_spi(uint32_t base, uint32_t bytes)
{
    return wch_spi_nor_init(&wch_board_spi_bus, base, bytes);
}

/* 使用 1 MiB 边界前的 64 KiB，保留现有高半区。 */
const WCH_NOR_DRIVER wch_board_nor = {
    .base = 0x0f0000u,
    .bytes = 64u * 1024u,
    .erase_bytes = WCH_SPI_NOR_ERASE_BYTES,
    .sectors = 80,
    .init = start_spi,
    .read = wch_spi_nor_read,
    .program = wch_spi_nor_program,
    .erase = wch_spi_nor_erase,
};
#else
#error "Choose exactly one board NOR device"
#endif
