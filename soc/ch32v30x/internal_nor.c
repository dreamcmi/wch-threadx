/**
 * SPDX-License-Identifier: Apache-2.0
 * @file internal_nor.c
 * @brief 在 CH32V307 的板级保留分区上提供 LevelX 的 4 KiB NOR 块接口。
 */
#include "internal_nor.h"
#include "ch32v30x_flash.h"
#include "tx_api.h"
#include <string.h>

/* 擦除后每个半字读出 E339。只对数据区做可逆转换，任意载荷均可表示。 */
#define ERASED 0xe339e339u
#define DATA_MASK (ERASED ^ UINT32_MAX)
#define BLOCK_BYTES 4096u
#define PAGE_BYTES 256u
#define HEADER_BYTES 512u
#define HEADER_WORDS 11u
#define RECORD_BYTES 8u
#define RECORD_TAG 0x59b0u

#define PARTITION_MIN (FLASH_BASE + 128u * 1024u)
#define PARTITION_LIMIT (FLASH_BASE + 288u * 1024u)

/* LevelX 6.5.2 使用 3 个块头字、1 个空闲位图字和 7 个扇区映射字。
 * 元数据频繁清位。将同一逻辑字的各版本顺序追加到块首 512 B，直到整块回收。
 * 一个物理半字在两次擦除间最多写一次，不需要中途擦除仍在使用的块头。 */
typedef struct
{
    uint32_t words[HEADER_WORDS];
    uint16_t used;
    uint8_t valid;
} block_header;

/* 单个存储线程独占控制器。按物理块索引，含保留的卷标识块，共 8 × 48 B。 */
static block_header headers[WCH_INTERNAL_NOR_MAX_BYTES / BLOCK_BYTES];
static uint32_t partition_base;
static uint32_t partition_bytes;
static int compact_headers;
volatile wch_internal_nor_failure wch_internal_nor_fault;

/** @brief 保留第一次失败的物理地址、状态和读回内容，不重写失败的半字。 */
static int failed(uint32_t address, uint32_t status, uint32_t expected, uint32_t actual,
                  FLASH_Status result)
{
    if (!wch_internal_nor_fault.address)
    {
        wch_internal_nor_fault.status = status;
        wch_internal_nor_fault.expected = expected;
        wch_internal_nor_fault.actual = actual;
        wch_internal_nor_fault.result = result;
        wch_internal_nor_fault.address = address;
    }
    return 0;
}

/** @brief EVT 链接脚本把 .data 初值放在程序末尾，兼容零地址别名和物理地址。 */
static int image_fits(uint32_t base)
{
    extern uint8_t _data_lma[], _data_vma[], _edata[];
    uintptr_t load = (uintptr_t)_data_lma;
    if (load < FLASH_BASE)
        load += FLASH_BASE;
    return load <= base && (uintptr_t)_edata >= (uintptr_t)_data_vma &&
           (uintptr_t)_edata - (uintptr_t)_data_vma <= base - load;
}

int wch_internal_nor_init(uint32_t base, uint32_t bytes)
{
    /* 新挂载必须从介质恢复。即使本次初始化失败，也不能沿用上一次的块头。 */
    partition_bytes = 0;
    memset(headers, 0, sizeof(headers));
    if (!bytes || bytes > WCH_INTERNAL_NOR_MAX_BYTES || (base | bytes) % BLOCK_BYTES ||
        base < PARTITION_MIN || base >= PARTITION_LIMIT || bytes > PARTITION_LIMIT - base ||
        !image_fits(base))
        return 0;

    uint32_t chip = *(const volatile uint32_t *)0x1ffff704u;
    uint16_t capacity = *(const volatile uint16_t *)0x1ffff7e0u;
    uint32_t max_clock = (FLASH->CTLR & FLASH_CTLR_SCKMOD) ? 60000000u : 120000000u;

    /* 只接受实板的 OBR[9:7] = 111，容量字本身不能说明当前零等待区大小。
     * 这些块共用 WPR 的最高位。不得为使用文件系统而改写读保护或写保护。 */
    if ((chip >> 20) != 0x307u || capacity != 288u ||
        (FLASH->OBR & (0x380u | FLASH_OBR_RDPRT | FLASH_OBR_OPTERR)) != 0x380u ||
        !(FLASH->WPR & FLASH_WRProt_Sectors31to127) || !SystemCoreClock ||
        SystemCoreClock > max_clock || (FLASH->STATR & FLASH_STATR_BSY))
        return 0;

    partition_base = base;
    partition_bytes = bytes;
    /* 旧卷的每个已初始化块都以旧记录开头，继续沿用原写法，方便回退固件。 */
    compact_headers = 1;
    for (uint32_t i = 0; i < bytes; i += BLOCK_BYTES)
    {
        uint16_t first = *(const volatile uint16_t *)(uintptr_t)(base + i);
        if (first >= RECORD_TAG && first < RECORD_TAG + HEADER_WORDS)
            compact_headers = 0;
    }
    return 1;
}

static int in_range(uint32_t offset, const void *data, uint32_t bytes)
{
    return data && bytes && !((offset | bytes | (uintptr_t)data) & 3u) &&
           offset < partition_bytes && bytes <= partition_bytes - offset;
}

static int erased(uint32_t address, uint32_t bytes)
{
    const volatile uint32_t *words = (const volatile uint32_t *)(uintptr_t)address;
    for (uint32_t i = 0; i < bytes / 4u; ++i)
        if (words[i] != ERASED)
            return 0;
    return 1;
}

/* LevelX 在扇区号的高位保存状态。非表内状态和大扇区号仍用完整记录。 */
static const uint32_t mapping_flags[] = {0, 0x80000000u, 0xc0000000u, 0xe0000000u};

/** @brief 交换载荷的第 9 和第 6 位，编码和解码使用同一变换。
 *  @details 编号加 4 后范围为 4～14，高两位至少一位为 1。交换后落在半字的
 *           位 14 和 10。旧编号 59B0～59BA 的这两位与擦除值相同，即使只写入
 *           部分位，也不会被识别为紧凑记录。
 */
static unsigned swap_bits(unsigned payload)
{
    unsigned different = ((payload >> 9) ^ (payload >> 6)) & 1u;
    return payload ^ (different << 9) ^ (different << 6);
}

/** @brief 11 位载荷附带零位计数，异或擦除值后最高位恒为 1，与旧记录区分。
 *  @details 计数可检出单比特错误和只完成部分位变化的编程。整个记录只写一次半字。
 */
static uint16_t compact_tag(unsigned payload)
{
    unsigned zeros = 11u - (unsigned)__builtin_popcount(payload);
    return (uint16_t)(((swap_bits(payload) << 4) | zeros) ^ ERASED);
}

/** @brief 块头和位图保存 7 位小值，映射保存 2 位状态和 5 位扇区号。0 表示用旧格式。 */
static uint16_t encode_record(unsigned index, uint32_t word)
{
    unsigned prefix = (index + 4u) << 7;
    if (index < 4)
        return word < 128u ? compact_tag(prefix | word) : 0;
    for (unsigned i = 0; i < sizeof(mapping_flags) / sizeof(mapping_flags[0]); ++i)
        if ((word & ~31u) == mapping_flags[i])
            return compact_tag(prefix | (i << 5) | (word & 31u));
    return 0;
}

/** @brief 首次访问时完整扫描记录。已占用但未提交的记录保留原槽，不能重编程。 */
static block_header *load_header(uint32_t address)
{
    block_header *header = &headers[(address - partition_base) / BLOCK_BYTES];
    if (header->valid)
        return header;

    const volatile uint32_t *record = (const volatile uint32_t *)(uintptr_t)address;
    memset(header->words, 0xff, sizeof(header->words));
    header->used = 0;
    for (uint32_t i = 0; i < HEADER_BYTES; i += RECORD_BYTES, record += 2)
    {
        uint32_t tag = record[0];
        uint32_t value = record[1];
        if (tag == ERASED && value == ERASED)
            continue;

        if (i != header->used)
            return NULL;
        header->used += RECORD_BYTES;
        uint16_t commit = (uint16_t)(tag >> 16);
        if (tag & 0x8000u)
        {
            unsigned payload = swap_bits(((uint16_t)tag ^ (uint16_t)ERASED) >> 4);
            unsigned index = (payload >> 7) - 4u;
            if (commit != (uint16_t)ERASED || value != ERASED || index >= HEADER_WORDS ||
                compact_tag(payload) != (uint16_t)tag)
                return NULL;
            uint32_t word = payload & 127u;
            if (index >= 4)
                word = mapping_flags[word >> 5] | (word & 31u);
            if (word & ~header->words[index])
                return NULL;
            header->words[index] = word;
            continue;
        }
        uint16_t index = (uint16_t)tag - RECORD_TAG;
        if (index >= HEADER_WORDS)
            return NULL;
        if (commit == (uint16_t)ERASED)
            continue;
        if (commit != (uint16_t)~tag)
            return NULL;
        header->words[index] = value;
    }
    header->valid = 1;
    return header;
}

int wch_internal_nor_read(uint32_t offset, void *data, uint32_t bytes)
{
    if (!in_range(offset, data, bytes))
        return 0;

    uint8_t *out = data;
    while (bytes)
    {
        uint32_t address = partition_base + offset;
        uint32_t pos = offset % BLOCK_BYTES;
        uint32_t n = (pos < HEADER_BYTES ? HEADER_BYTES : BLOCK_BYTES) - pos;
        if (n > bytes)
            n = bytes;
        if (pos < HEADER_BYTES)
        {
            const block_header *header = load_header(address - pos);
            if (!header)
                return 0;
            uint32_t copy = 0;
            if (pos < sizeof(header->words))
            {
                copy = sizeof(header->words) - pos;
                if (copy > n)
                    copy = n;
                memcpy(out, (const uint8_t *)header->words + pos, copy);
            }
            if (copy < n)
                memset(out + copy, 0xff, n - copy);
        }
        else
        {
            const volatile uint32_t *flash = (const volatile uint32_t *)(uintptr_t)address;
            for (uint32_t i = 0; i < n; i += 4)
            {
                uint32_t value = *flash++ ^ DATA_MASK;
                memcpy(out + i, &value, sizeof(value));
            }
        }
        offset += n;
        out += n;
        bytes -= n;
    }
    return 1;
}

/** @brief 临界区只包含一次编程及回读。先排空控制寄存器写，再从 Flash 核对结果。 */
static int program_half(uint32_t address, uint16_t data)
{
    if (data == (uint16_t)ERASED)
        return 1;
    UINT state = tx_interrupt_control(TX_INT_DISABLE);
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_WRPRTERR | FLASH_FLAG_EOP);
    FLASH_Status result = FLASH_ProgramHalfWord(address, data);
    FLASH_Lock();
    __sync_synchronize();
    uint32_t status = FLASH->STATR;
    FLASH_ClearFlag(FLASH_FLAG_EOP);
    uint16_t actual = *(const volatile uint16_t *)(uintptr_t)address;
    tx_interrupt_control(state);
    if (result != FLASH_COMPLETE || actual != data)
        return failed(address, status, data, actual, result);
    return 1;
}

/** @brief 整批检查记录余量和清位方向。完整记录以编号反码提交，紧凑记录一次写完。 */
static int append_header(uint32_t base, uint32_t pos, const void *data, uint32_t bytes)
{
    block_header *header = load_header(base);
    if (!header || pos + bytes > sizeof(header->words))
        return 0;

    uint32_t values[HEADER_WORDS];
    memcpy(values, data, bytes);
    uint32_t needed = 0;
    for (uint32_t i = 0; i < bytes / 4u; ++i)
    {
        uint32_t old = header->words[pos / 4u + i];
        if (values[i] & ~old)
            return 0;
        if (values[i] != old)
            needed += RECORD_BYTES;
    }
    if (!needed)
        return 1;
    /* 写前失效。被中断或中途失败后，下次从介质恢复已提交的字及已占用槽。 */
    header->valid = 0;
    uint32_t address = base + header->used;
    if (needed > HEADER_BYTES - header->used || !erased(address, needed))
        return 0;

    for (uint32_t i = 0; i < bytes / 4u; ++i)
    {
        uint32_t index = pos / 4u + i;
        uint16_t tag = RECORD_TAG + index;
        uint32_t value = values[i];
        if (value == header->words[index])
            continue;
        uint16_t code = compact_headers ? encode_record(index, value) : 0;
        if (code)
        {
            if (!program_half(address, code))
                return 0;
        }
        else if (!program_half(address, tag) || !program_half(address + 4, (uint16_t)value) ||
                 !program_half(address + 6, (uint16_t)(value >> 16)) ||
                 !program_half(address + 2, (uint16_t)~tag))
            return 0;
        header->words[index] = value;
        address += RECORD_BYTES;
    }
    header->used += needed;
    header->valid = 1;
    return 1;
}

/** @brief LevelX 每次向新分配的扇区写 512 B，使用两次 256 B 快速页编程。 */
static int program_data(uint32_t address, const uint8_t *data, uint32_t bytes)
{
    if (!erased(address, bytes))
        return 0;

    if ((address | bytes) % PAGE_BYTES)
    {
        for (uint32_t i = 0; i < bytes; i += 4)
        {
            uint32_t value;
            memcpy(&value, data + i, sizeof(value));
            value ^= DATA_MASK;
            if (!program_half(address + i, (uint16_t)value) ||
                !program_half(address + i + 2, (uint16_t)(value >> 16)))
                return 0;
        }
        return 1;
    }

    uint32_t page[PAGE_BYTES / 4u];
    while (bytes)
    {
        uint32_t changed = 0;
        memcpy(page, data, sizeof(page));
        for (unsigned i = 0; i < PAGE_BYTES / 4u; ++i)
        {
            changed |= ~page[i];
            page[i] ^= DATA_MASK;
        }
        /* 全 FF 逻辑页已由擦除态表示，无需向同一物理页反复发送编程命令。 */
        if (changed)
        {
            UINT state = tx_interrupt_control(TX_INT_DISABLE);
            FLASH_Unlock_Fast();
            FLASH_ClearFlag(FLASH_FLAG_WRPRTERR | FLASH_FLAG_EOP);
            FLASH_ProgramPage_Fast(address, page);
            FLASH_Lock_Fast();
            FLASH_Lock();
            __sync_synchronize();
            uint32_t status = FLASH->STATR;
            FLASH_Status result = FLASH_GetStatus();
            FLASH_ClearFlag(FLASH_FLAG_EOP);
            tx_interrupt_control(state);

            /* 控制器已重新上锁，整页比较不再占用中断关闭时间。 */
            const volatile uint32_t *flash = (const volatile uint32_t *)(uintptr_t)address;
            for (unsigned i = 0; i < PAGE_BYTES / 4u; ++i)
            {
                uint32_t actual = flash[i];
                if (result != FLASH_COMPLETE || actual != page[i])
                    return failed(address + i * 4u, status, page[i], actual, result);
            }
        }
        address += PAGE_BYTES;
        data += PAGE_BYTES;
        bytes -= PAGE_BYTES;
    }
    return 1;
}

int wch_internal_nor_program(uint32_t offset, const void *data, uint32_t bytes)
{
    uint32_t pos = offset % BLOCK_BYTES;
    if (!in_range(offset, data, bytes) || bytes > BLOCK_BYTES - pos)
        return 0;

    uint32_t address = partition_base + offset;
    if (pos < HEADER_BYTES)
        return append_header(address - pos, pos, data, bytes);
    if (program_data(address, data, bytes))
        return 1;
    headers[offset / BLOCK_BYTES].valid = 0;
    return 0;
}

int wch_internal_nor_erase(uint32_t offset)
{
    if (offset % BLOCK_BYTES || offset >= partition_bytes)
        return 0;

    headers[offset / BLOCK_BYTES].valid = 0;
    uint32_t address = partition_base + offset;
    UINT state = tx_interrupt_control(TX_INT_DISABLE);
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_WRPRTERR | FLASH_FLAG_EOP);
    FLASH_Status result = FLASH_ErasePage(address);
    FLASH_Lock();
    __sync_synchronize();
    uint32_t status = FLASH->STATR;
    FLASH_ClearFlag(FLASH_FLAG_EOP);
    tx_interrupt_control(state);

    /* 4 KiB 校验在临界区外完成，发生错误时给出第一处异常的确切地址。 */
    const volatile uint32_t *flash = (const volatile uint32_t *)(uintptr_t)address;
    for (unsigned i = 0; i < BLOCK_BYTES / 4u; ++i)
    {
        uint32_t actual = flash[i];
        if (result != FLASH_COMPLETE || actual != ERASED)
            return failed(address + i * 4u, status, ERASED, actual, result);
    }
    return 1;
}
