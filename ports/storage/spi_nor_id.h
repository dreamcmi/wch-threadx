/**
 * SPDX-License-Identifier: Apache-2.0
 * @file spi_nor_id.h
 * @brief 按完整 JEDEC ID 识别与现有指令集兼容的 SPI NOR，不依赖具体总线。
 */
#ifndef WCH_SPI_NOR_ID_H
#define WCH_SPI_NOR_ID_H
#include <stdint.h>
#include <stddef.h>

typedef struct
{
    uint32_t id;
    uint32_t capacity; /**< 总字节数。 */
    uint32_t page;     /**< 页编程边界，单位为字节。 */
    uint32_t sector;   /**< 20h 指令擦除的字节数。 */
} wch_spi_nor_geometry;

/** @brief 仅登记已核对三字节地址、状态位和擦写指令的型号。
 *  @param id 按厂商、类型、容量字节顺序拼接的 24 位 JEDEC ID。
 *  @return 静态参数表中的匹配项，未知型号返回空指针。
 */
static inline const wch_spi_nor_geometry *wch_spi_nor_identify(uint32_t id)
{
    static const wch_spi_nor_geometry devices[] = {
        {0xef4015u, 2u * 1024u * 1024u, 256u, 4096u}, /* W25Q16 */
    };
    for (unsigned i = 0; i < sizeof(devices) / sizeof(devices[0]); ++i)
        if (devices[i].id == id)
            return &devices[i];
    return NULL;
}

#endif
