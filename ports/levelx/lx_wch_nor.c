/**
 * SPDX-License-Identifier: Apache-2.0
 * @file lx_wch_nor.c
 * @brief 从同步 NOR 分区提供 LevelX 块驱动。首个擦除块留给卷标识。
 */
#include "lx_wch_nor.h"
#include <string.h>

enum
{
    BLOCK_BYTES = 4096,
    /* 这是供 LevelX 计算偏移的虚拟基址，不对应 MCU 上的实际存储器。 */
    ORIGIN = 0x10000000
};
_Static_assert(LX_NOR_SECTOR_SIZE * sizeof(ULONG) == WCH_NOR_SECTOR_BYTES, "invalid sector size");

static WCH_LX_NOR *owner(LX_NOR_FLASH *flash)
{
    return flash->lx_nor_flash_driver_info_ptr;
}

/** @brief 保留首个错误，阻止本次请求余下的回调继续操作物理介质。 */
static UINT system_error(LX_NOR_FLASH *flash, UINT code)
{
    WCH_LX_NOR *nor = owner(flash);
    if (!nor->error)
        nor->error = code;
    return LX_ERROR;
}

/** @brief 地址减去虚拟基址后再跳过保留块，检查整个请求，避免偏移溢出。 */
static int valid(const WCH_NOR_DRIVER *driver, uintptr_t offset, ULONG words)
{
    uint32_t limit = driver->bytes - BLOCK_BYTES;
    return !(offset & 3u) && offset < limit && words && words <= (limit - offset) / sizeof(ULONG);
}

static UINT read_words(LX_NOR_FLASH *flash, ULONG *address, ULONG *data, ULONG words)
{
    const WCH_NOR_DRIVER *driver = owner(flash)->driver;
    uintptr_t offset = (uintptr_t)address - ORIGIN;
    if (owner(flash)->error || !valid(driver, offset, words) ||
        !driver->read(offset + BLOCK_BYTES, data, words * sizeof(ULONG)))
        return system_error(flash, LX_ERROR);
    return LX_SUCCESS;
}

static UINT write_words(LX_NOR_FLASH *flash, ULONG *address, ULONG *data, ULONG words)
{
    const WCH_NOR_DRIVER *driver = owner(flash)->driver;
    uintptr_t offset = (uintptr_t)address - ORIGIN;
    if (owner(flash)->error || !valid(driver, offset, words) ||
        !driver->program(offset + BLOCK_BYTES, data, words * sizeof(ULONG)))
        return system_error(flash, LX_ERROR);
    return LX_SUCCESS;
}

static UINT erase_block(LX_NOR_FLASH *flash, ULONG block, ULONG count)
{
    (void)count;
    if (owner(flash)->error || block >= flash->lx_nor_flash_total_blocks ||
        !owner(flash)->driver->erase((block + 1) * BLOCK_BYTES))
        return system_error(flash, LX_ERROR);
    return LX_SUCCESS;
}

/** @brief 检查整个范围。失败或非空都不能触发首次格式化。 */
static UINT check_blank(WCH_LX_NOR *nor, ULONG offset, ULONG bytes)
{
    for (ULONG pos = 0; pos < bytes; pos += sizeof(nor->scratch))
    {
        if (!nor->driver->read(offset + pos, nor->scratch, sizeof(nor->scratch)))
            return LX_ERROR;
        for (UINT j = 0; j < LX_NOR_SECTOR_SIZE; ++j)
            if (nor->scratch[j] != 0xffffffffu)
                return LX_SYSTEM_INVALID_FORMAT;
    }
    return LX_SUCCESS;
}

static UINT verify_block(LX_NOR_FLASH *flash, ULONG block)
{
    if (owner(flash)->error || block >= flash->lx_nor_flash_total_blocks)
        return system_error(flash, LX_ERROR);
    UINT status = check_blank(owner(flash), (block + 1) * BLOCK_BYTES, BLOCK_BYTES);
    /* 非空块可由 LevelX 回收。总线读取失败则禁止随后的擦除。 */
    if (status == LX_ERROR)
        return system_error(flash, status);
    return status == LX_SUCCESS ? LX_SUCCESS : LX_ERROR;
}

static UINT bind_nor(LX_NOR_FLASH *flash)
{
    WCH_LX_NOR *nor = owner(flash);
    flash->lx_nor_flash_base_address = (ULONG *)ORIGIN;
    flash->lx_nor_flash_total_blocks = nor->driver->bytes / BLOCK_BYTES - 1;
    flash->lx_nor_flash_words_per_block = BLOCK_BYTES / sizeof(ULONG);
    flash->lx_nor_flash_sector_buffer = nor->scratch;
    flash->lx_nor_flash_driver_read = read_words;
    flash->lx_nor_flash_driver_write = write_words;
    flash->lx_nor_flash_driver_block_erase = erase_block;
    flash->lx_nor_flash_driver_block_erased_verify = verify_block;
    flash->lx_nor_flash_driver_system_error = system_error;
    return LX_SUCCESS;
}

/** @brief 保持既有卷标识布局，容量不匹配时不得接管原卷。 */
static void signature(const WCH_NOR_DRIVER *driver, ULONG tag[4])
{
    tag[0] = 0x57434831;
    tag[1] = 0x4c584658;
    tag[2] = driver->bytes;
    tag[3] = driver->sectors;
}

UINT wch_lx_open(WCH_LX_NOR *nor, const WCH_NOR_DRIVER *driver, UINT *fresh)
{
    if (!nor || !driver || !fresh || !driver->init || !driver->read || !driver->program ||
        !driver->erase || nor->flash.lx_nor_flash_state == LX_NOR_FLASH_OPENED)
        return LX_ERROR;

    /* 留一块存标识，至少两块供回收。每个数据块有七个 512 B 扇区。 */
    if (driver->erase_bytes != BLOCK_BYTES || driver->base % BLOCK_BYTES ||
        driver->bytes % BLOCK_BYTES || driver->bytes < 5u * BLOCK_BYTES ||
        driver->bytes > UINT32_MAX - ORIGIN || driver->base > UINT32_MAX - driver->bytes ||
        driver->sectors < 8 || driver->sectors > (driver->bytes / BLOCK_BYTES - 3u) * 7u)
        return LX_SYSTEM_INVALID_FORMAT;

    ULONG tag[4];
    nor->driver = driver;
    nor->error = 0;
    if (!driver->init(driver->base, driver->bytes) ||
        !driver->read(WCH_NOR_SECTOR_BYTES, nor->scratch, sizeof(tag)))
        return LX_ERROR;
    signature(driver, tag);
    *fresh = memcmp(nor->scratch, tag, sizeof(tag)) != 0;
    if (*fresh)
    {
        UINT status = check_blank(nor, 0, driver->bytes);
        if (status != LX_SUCCESS)
            return status;
    }

    return lx_nor_flash_open_extended(&nor->flash, "NOR", bind_nor, nor);
}

UINT wch_lx_mark(WCH_LX_NOR *nor)
{
    ULONG tag[4];
    if (!nor || nor->flash.lx_nor_flash_state != LX_NOR_FLASH_OPENED || nor->error)
        return LX_ERROR;
    signature(nor->driver, tag);
    return nor->driver->program(WCH_NOR_SECTOR_BYTES, tag, sizeof(tag)) ? LX_SUCCESS : LX_ERROR;
}
