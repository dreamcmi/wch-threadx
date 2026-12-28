/**
 * SPDX-License-Identifier: Apache-2.0
 * @file spi_nor.c
 * @brief JEDEC SPI NOR 识别、分区保护、页编程和扇区擦除。只依赖同步 SPI 总线。
 */
#include "spi_nor.h"
#include "spi_nor_id.h"
#include <string.h>

enum
{
    READ_ID = 0x9f,
    READ_STATUS = 0x05,
    WRITE_ENABLE = 0x06,
    READ_DATA = 0x03,
    PROGRAM_PAGE = 0x02,
    ERASE_SECTOR = 0x20,
    BUSY = 0x01,
    WRITE_LATCH = 0x02,
    BLOCK_PROTECT = 0x1c,
    MAX_PAGE_BYTES = 256
};

static struct
{
    const wch_spi_bus *bus;
    const wch_spi_nor_geometry *chip;
    uint32_t id;
    uint32_t base;
    uint32_t bytes;
    uint8_t protected_blocks;
} nor;

/** @brief 设备掉线或传输超时后撤销绑定，避免继续使用状态不明的芯片。 */
static int command(uint8_t op, uint32_t address, const uint8_t *tx, uint8_t *rx, uint32_t bytes)
{
    uint8_t header[] = {op, (uint8_t)(address >> 16), (uint8_t)(address >> 8), (uint8_t)address};
    uint32_t n = (op == READ_DATA || op == PROGRAM_PAGE || op == ERASE_SECTOR) ? 4u : 1u;
    if (nor.bus->transfer(header, n, tx, rx, bytes))
        return 1;
    nor.chip = NULL;
    return 0;
}

/** @brief 短编程先轮询，擦除等长操作通过板级回调等待，超时则停止访问。 */
static int wait_idle(unsigned timeout_ms, unsigned polls)
{
    uint8_t status;
    for (unsigned i = 0;; ++i)
    {
        if (!command(READ_STATUS, 0, NULL, &status, 1))
            return 0;
        if (!(status & BUSY))
        {
            nor.protected_blocks = status & BLOCK_PROTECT;
            return !(status & WRITE_LATCH);
        }
        if (i >= polls)
        {
            if (!timeout_ms || !nor.bus->wait_ms())
                return 0;
            --timeout_ms;
        }
    }
}

uint32_t wch_spi_nor_id(void)
{
    return nor.id;
}

int wch_spi_nor_init(const wch_spi_bus *bus, uint32_t base, uint32_t bytes)
{
    nor.chip = NULL;
    nor.id = 0;
    if (!bus || !bus->init || !bus->transfer || !bus->wait_ms || !bytes || !bus->init())
        return 0;
    nor.bus = bus;
    uint8_t id[3];
    if (!wait_idle(1000, 8) || !command(READ_ID, 0, NULL, id, sizeof(id)))
        return 0;
    nor.id = ((uint32_t)id[0] << 16) | ((uint32_t)id[1] << 8) | id[2];
    const wch_spi_nor_geometry *chip = wch_spi_nor_identify(nor.id);
    if (!chip || chip->capacity > (1u << 24) || chip->sector != WCH_SPI_NOR_ERASE_BYTES ||
        !chip->page || chip->page > MAX_PAGE_BYTES || chip->sector % chip->page ||
        base % chip->sector || bytes % chip->sector || base >= chip->capacity ||
        bytes > chip->capacity - base)
        return 0;
    nor.base = base;
    nor.bytes = bytes;
    nor.chip = chip;
    return 1;
}

/** @brief 用差值检查范围，防止偏移与长度相加溢出。 */
static int in_partition(uint32_t offset, uint32_t bytes)
{
    return nor.chip && bytes && offset < nor.bytes && bytes <= nor.bytes - offset;
}

int wch_spi_nor_read(uint32_t offset, void *data, uint32_t bytes)
{
    return data && in_partition(offset, bytes) &&
           command(READ_DATA, nor.base + offset, NULL, data, bytes);
}

/** @brief 不改变写保护设置。每次操作确认写使能，完成后检查 BUSY、WEL 均已清零。 */
static int modify(uint8_t op, uint32_t offset, const uint8_t *data, uint32_t bytes)
{
    uint8_t status;
    unsigned polls = 8;
    if (op == PROGRAM_PAGE && nor.bus->program_polls)
        polls = nor.bus->program_polls();
    if (nor.protected_blocks || !command(WRITE_ENABLE, 0, NULL, NULL, 0) ||
        !command(READ_STATUS, 0, NULL, &status, 1) ||
        (status & (BUSY | WRITE_LATCH | BLOCK_PROTECT)) != WRITE_LATCH ||
        !command(op, nor.base + offset, data, NULL, bytes) ||
        !wait_idle(op == PROGRAM_PAGE ? 20 : 1000, polls))
    {
        nor.chip = NULL;
        return 0;
    }
    return 1;
}

int wch_spi_nor_program(uint32_t offset, const void *data, uint32_t bytes)
{
    const uint8_t *src = data;
    uint8_t buffer[MAX_PAGE_BYTES];
    if (!src || !in_partition(offset, bytes) || nor.protected_blocks)
        return 0;
    uint32_t page = nor.chip->page;
    while (bytes)
    {
        /* 页编程跨界会从本页开头回绕，首段和尾段都可能不足一页。 */
        uint32_t count = page - offset % page;
        if (count > bytes)
            count = bytes;
        if (!wch_spi_nor_read(offset, buffer, count))
            return 0;
        for (uint32_t i = 0; i < count; ++i)
            if ((buffer[i] & src[i]) != src[i])
                return 0;
        if (memcmp(buffer, src, count) &&
            (!modify(PROGRAM_PAGE, offset, src, count) ||
             !wch_spi_nor_read(offset, buffer, count) || memcmp(buffer, src, count)))
            return 0;
        offset += count;
        src += count;
        bytes -= count;
    }
    return 1;
}

int wch_spi_nor_erase(uint32_t offset)
{
    if (!in_partition(offset, WCH_SPI_NOR_ERASE_BYTES) || offset % nor.chip->sector ||
        nor.protected_blocks || !modify(ERASE_SECTOR, offset, NULL, 0))
        return 0;
    /* LevelX 回收路径不会再次检查擦除结果。保护位也可能让器件忽略命令。 */
    uint8_t buffer[MAX_PAGE_BYTES];
    uint32_t page = nor.chip->page;
    for (uint32_t i = 0; i < nor.chip->sector; i += page)
    {
        if (!wch_spi_nor_read(offset + i, buffer, page))
            return 0;
        for (uint32_t j = 0; j < page; ++j)
            if (buffer[j] != 0xff)
                return 0;
    }
    return 1;
}
