/**
 * SPDX-License-Identifier: Apache-2.0
 * @file internal_nor.c
 * @brief CH32H417 片内 Flash 的 LevelX 块映射，隔离 4/8 KiB 擦除粒度及物理擦除值。
 */
#include "internal_nor.h"
#include "ch32h417_flash.h"
#include "ch32h417_dbgmcu.h"
#include "tx_api.h"
#include <string.h>

#if !defined(Core_V5F) || Run_Core != 1 || !defined(WCH_LEVELX_INTERNAL)
#error "H417 internal Flash requires the dedicated V5F single-core image"
#endif

#define ERASED 0xE339E339u
#define DATA_MASK (ERASED ^ UINT32_MAX)
#define HEADER_BYTES 512u
#define RECORD_TAG 0x4C00u
#define RECORD_BYTES 8u

/* 4 KiB 逻辑块含 3 个块头字、1 个位图字和 7 个映射字。物理半字只编程一次。 */
typedef struct
{
    uint32_t words[11];
    uint32_t used;
} block_header;

static block_header headers[WCH_H4_NOR_BYTES / WCH_H4_NOR_BLOCK];
static uint32_t partition;
static uint32_t page_size;

/** @brief 检查物理地址起的整个字对齐区间，包含未映射到 LevelX 的保留空间。 */
static int blank(uint32_t address, uint32_t bytes)
{
    const volatile uint32_t *src = (const volatile uint32_t *)(uintptr_t)address;
    for (uint32_t i = 0; i < bytes / 4u; i++)
        if (src[i] != ERASED)
            return 0;
    return 1;
}

/** @brief 依次重放已提交的块头记录，遇到间隙、未完成或非法的修改即拒绝接管。 */
static int recover_header(block_header *header, uint32_t address)
{
    memset(header->words, 0xFF, sizeof(header->words));
    header->used = 0;
    for (uint32_t pos = 0; pos < HEADER_BYTES; pos += RECORD_BYTES)
    {
        const volatile uint32_t *src = (const volatile uint32_t *)(uintptr_t)(address + pos);
        uint32_t marker = src[0];
        uint32_t data = src[1];
        if (marker == ERASED && data == ERASED)
            continue;
        uint32_t index = (uint16_t)marker - RECORD_TAG;
        if (pos != header->used || index >= sizeof(header->words) / 4u ||
            (marker >> 16) != (uint16_t)~marker)
            return 0;
        uint32_t word = data ^ DATA_MASK;
        if (word == header->words[index] || (word & ~header->words[index]))
            return 0;
        header->words[index] = word;
        header->used += RECORD_BYTES;
    }
    return 1;
}

int wch_h4_nor_init(uint32_t base, uint32_t bytes)
{
    partition = 0;
    page_size = FLASH_GetCapacity() == FLASHCapacity_960K ? 8192u : 4096u;
    if ((DBGMCU_GetCHIPID() & 0xFFFFFF0Fu) != 0x4170050Du || bytes != WCH_H4_NOR_BYTES ||
        (base != FLASH_BASE + 104u * page_size && base != FLASH_BASE + 112u * page_size) ||
        !(FLASH_GetWriteProtectionOptionByte() & FLASH_WRProt_Sectors31to119) ||
        (FLASH->OBR & (FLASH_OBR_RDPRT | FLASH_OBR_OPTERR)) ||
        (FLASH->STATR & (FLASH_STATR_BSY | FLASH_STATR_WRBSY)))
        return 0;

    /* V5F 从 ITCM 运行，V3F 引导后休眠。按 EVT 退出增强读，不改写选项字。 */
    UINT state = tx_interrupt_control(TX_INT_DISABLE);
    FLASH_Unlock();
    FLASH_Enhance_Mode(DISABLE);
    FLASH_Lock();
    __sync_synchronize();
    tx_interrupt_control(state);
    if ((FLASH->ACTLR & FLASH_ACTLR_EHMOD) || !blank(base, HEADER_BYTES))
        return 0;

    for (uint32_t i = 0; i < WCH_H4_NOR_BYTES / WCH_H4_NOR_BLOCK; ++i)
    {
        uint32_t address = base + i * page_size;
        if (!blank(address + WCH_H4_NOR_BLOCK, page_size - WCH_H4_NOR_BLOCK) ||
            !recover_header(&headers[i], address))
            return 0;
    }
    partition = base;
    return 1;
}

/** @brief 仅接受已挂载分区内的非空字对齐请求，拒绝偏移越界和长度溢出。 */
static int valid(uint32_t offset, const void *data, uint32_t bytes)
{
    return partition && data && bytes && !((offset | bytes | (uintptr_t)data) & 3u) &&
           offset < WCH_H4_NOR_BYTES && bytes <= WCH_H4_NOR_BYTES - offset;
}

int wch_h4_nor_read(uint32_t offset, void *data, uint32_t bytes)
{
    if (!valid(offset, data, bytes))
        return 0;
    uint8_t *dst = data;
    for (uint32_t i = 0; i < bytes; i += 4u)
    {
        uint32_t block = (offset + i) / WCH_H4_NOR_BLOCK;
        uint32_t pos = (offset + i) % WCH_H4_NOR_BLOCK;
        uint32_t word = UINT32_MAX;
        if (pos < sizeof(headers[block].words))
            word = headers[block].words[pos / 4u];
        else if (pos >= HEADER_BYTES)
        {
            uint32_t address = partition + block * page_size + pos;
            word = *(const volatile uint32_t *)(uintptr_t)address ^ DATA_MASK;
        }
        memcpy(dst + i, &word, sizeof(word));
    }
    return 1;
}

/** @brief 保护单次半字编程，锁回控制器并排空总线写后校验，再恢复原中断状态。 */
static int program_half(uint32_t address, uint16_t value)
{
    if (value == (uint16_t)ERASED)
        return 1;
    UINT state = tx_interrupt_control(TX_INT_DISABLE);
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_WRPRTERR | FLASH_FLAG_EOP);
    FLASH_Status result = FLASH_ProgramHalfWord(address, value);
    FLASH_Lock();
    __sync_synchronize();
    uint16_t actual = *(const volatile uint16_t *)(uintptr_t)address;
    FLASH_ClearFlag(FLASH_FLAG_EOP);
    tx_interrupt_control(state);
    return result == FLASH_COMPLETE && actual == value;
}

/** @brief 数据字做可逆异或，逻辑全 1 对应物理擦除值，逻辑 E339 则正常写入。 */
static int program_word(uint32_t address, uint32_t word)
{
    word ^= DATA_MASK;
    return program_half(address, (uint16_t)word) &&
           program_half(address + 2u, (uint16_t)(word >> 16));
}

/** @brief 在块首 512 字节内顺序追加变更，最后写编号反码作为提交标记。 */
static int append_header(block_header *header, uint32_t base, uint32_t pos, const void *data,
                         uint32_t bytes)
{
    if (pos + bytes > sizeof(header->words))
        return 0;
    uint32_t words[11];
    memcpy(words, data, bytes);
    uint32_t needed = 0;
    for (uint32_t i = 0; i < bytes / 4u; ++i)
    {
        uint32_t old = header->words[pos / 4u + i];
        if (words[i] & ~old)
            return 0;
        if (words[i] != old)
            needed += RECORD_BYTES;
    }
    if (needed > HEADER_BYTES - header->used || !blank(base + header->used, needed))
        return 0;
    for (uint32_t i = 0; i < bytes / 4u; ++i)
    {
        uint32_t index = pos / 4u + i;
        if (header->words[index] == words[i])
            continue;
        uint32_t addr = base + header->used;
        uint16_t tag = RECORD_TAG + index;
        if (!program_half(addr, tag) || !program_word(addr + 4u, words[i]) ||
            !program_half(addr + 2u, (uint16_t)~tag))
            return 0;
        header->used += RECORD_BYTES;
        header->words[index] = words[i];
    }
    return 1;
}

int wch_h4_nor_program(uint32_t offset, const void *data, uint32_t bytes)
{
    uint32_t pos = offset % WCH_H4_NOR_BLOCK;
    if (!valid(offset, data, bytes) || bytes > WCH_H4_NOR_BLOCK - pos)
        return 0;
    uint32_t block = offset / WCH_H4_NOR_BLOCK;
    uint32_t base = partition + block * page_size;
    /* 第 0 页专供通用适配层登记 16 字节卷标识。 */
    if (!block && (pos != HEADER_BYTES || bytes != 16u))
        return 0;
    if (pos < HEADER_BYTES)
        return append_header(&headers[block], base, pos, data, bytes);
    if (!blank(base + pos, bytes))
        return 0;
    for (uint32_t i = 0; i < bytes; i += 4u)
    {
        uint32_t word;
        memcpy(&word, (const uint8_t *)data + i, sizeof(word));
        if (!program_word(base + pos + i, word))
            return 0;
    }
    return 1;
}

int wch_h4_nor_erase(uint32_t offset)
{
    if (!partition || !offset || offset % WCH_H4_NOR_BLOCK || offset >= WCH_H4_NOR_BYTES)
        return 0;
    uint32_t block = offset / WCH_H4_NOR_BLOCK;
    uint32_t address = partition + block * page_size;
    /* 临界区只覆盖硬件操作，恢复中断后再校验整个物理页。 */
    UINT state = tx_interrupt_control(TX_INT_DISABLE);
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_WRPRTERR | FLASH_FLAG_EOP);
    FLASH_Status result = FLASH_ErasePage(address);
    FLASH_Lock();
    __sync_synchronize();
    FLASH_ClearFlag(FLASH_FLAG_EOP);
    tx_interrupt_control(state);
    if (result != FLASH_COMPLETE || !blank(address, page_size))
        return 0;
    return recover_header(&headers[block], address);
}
