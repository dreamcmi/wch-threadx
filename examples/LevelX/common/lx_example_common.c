/**
 * SPDX-License-Identifier: Apache-2.0
 * @file lx_example_common.c
 * @brief LevelX 示例公共实现：紧凑 RAM 模拟 NOR/NAND Flash 驱动及 FileX 桥接驱动。
 */
#include "lx_example_common.h"

const char *lx_ex_status_str(UINT status)
{
    switch (status)
    {
    case LX_SUCCESS:
        return "LX_SUCCESS";
    case LX_ERROR:
        return "LX_ERROR";
    case LX_NO_SECTORS:
        return "LX_NO_SECTORS";
    case LX_SECTOR_NOT_FOUND:
        return "LX_SECTOR_NOT_FOUND";
    case LX_NO_PAGES:
        return "LX_NO_PAGES";
    case LX_INVALID_WRITE:
        return "LX_INVALID_WRITE";
    case LX_NAND_ERROR_CORRECTED:
        return "LX_NAND_ERROR_CORRECTED";
    case LX_NAND_ERROR_NOT_CORRECTED:
        return "LX_NAND_ERROR_NOT_CORRECTED";
    case LX_NO_MEMORY:
        return "LX_NO_MEMORY";
    case LX_DISABLED:
        return "LX_DISABLED";
    case LX_BAD_BLOCK:
        return "LX_BAD_BLOCK";
    case LX_NO_BLOCKS:
        return "LX_NO_BLOCKS";
    case LX_NOT_SUPPORTED:
        return "LX_NOT_SUPPORTED";
    case LX_SYSTEM_INVALID_FORMAT:
        return "LX_SYSTEM_INVALID_FORMAT";
    case LX_SYSTEM_INVALID_BLOCK:
        return "LX_SYSTEM_INVALID_BLOCK";
    default:
        return "LX_OTHER";
    }
}

/* ============================================================================
 * 1. 紧凑 RAM 模拟 NOR Flash 驱动实现
 * ============================================================================ */
#if defined(WCH_LEVELX_NOR_SIM) || (!defined(WCH_LEVELX_HW) && !defined(WCH_LEVELX_NAND_SIM))

#ifndef LX_NOR_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
static LX_EX_NOR_SIM *g_nor_sim_fallback = NULL;
#endif

static LX_EX_NOR_SIM *nor_sim_from_cb(LX_NOR_FLASH *nor_flash)
{
#ifdef LX_NOR_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    return (LX_EX_NOR_SIM *)nor_flash->lx_nor_flash_driver_info_ptr;
#else
    EXAMPLE_UNUSED(nor_flash);
    return g_nor_sim_fallback;
#endif
}

static UINT nor_sim_addr_to_index(const LX_EX_NOR_SIM *sim, const ULONG *flash_address, ULONG words,
                                  ULONG *out_index)
{
    uintptr_t base = (uintptr_t)&sim->memory[0];
    uintptr_t addr = (uintptr_t)flash_address;
    if (addr < base || ((addr - base) % sizeof(ULONG)) != 0u)
    {
        return LX_ERROR;
    }
    ULONG index = (ULONG)((addr - base) / sizeof(ULONG));
    if (index >= LX_EX_NOR_TOTAL_WORDS || words > (LX_EX_NOR_TOTAL_WORDS - index))
    {
        return LX_ERROR;
    }
    *out_index = index;
    return LX_SUCCESS;
}

#ifdef LX_NOR_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
static UINT nor_sim_read(LX_NOR_FLASH *nor_flash, ULONG *flash_address, ULONG *destination,
                         ULONG words)
#else
static UINT nor_sim_read(ULONG *flash_address, ULONG *destination, ULONG words)
#endif
{
#ifdef LX_NOR_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    LX_EX_NOR_SIM *sim = nor_sim_from_cb(nor_flash);
#else
    LX_EX_NOR_SIM *sim = nor_sim_from_cb(NULL);
#endif
    ULONG index = 0u;
    if (sim == NULL || destination == NULL ||
        nor_sim_addr_to_index(sim, flash_address, words, &index) != LX_SUCCESS)
    {
        return LX_ERROR;
    }

    sim->read_calls++;
    for (ULONG i = 0u; i < words; ++i)
    {
        destination[i] = sim->memory[index + i];
    }
    return LX_SUCCESS;
}

#ifdef LX_NOR_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
static UINT nor_sim_write(LX_NOR_FLASH *nor_flash, ULONG *flash_address, ULONG *source, ULONG words)
#else
static UINT nor_sim_write(ULONG *flash_address, ULONG *source, ULONG words)
#endif
{
#ifdef LX_NOR_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    LX_EX_NOR_SIM *sim = nor_sim_from_cb(nor_flash);
#else
    LX_EX_NOR_SIM *sim = nor_sim_from_cb(NULL);
#endif
    ULONG index = 0u;
    if (sim == NULL || source == NULL ||
        nor_sim_addr_to_index(sim, flash_address, words, &index) != LX_SUCCESS)
    {
        return LX_ERROR;
    }

    /* 模拟掉电拦截：一旦触发掉电或到达注入序号，模拟半写/中断并返回错误。 */
    if (sim->power_lost != 0u)
    {
        return LX_ERROR;
    }
    if (sim->write_fail_after != 0u)
    {
        sim->write_ops_since_arm++;
        if (sim->write_ops_since_arm >= sim->write_fail_after)
        {
            /* 若是整扇区数据写（多字），故意先写入前半部分再断电，模拟真实中途掉电。 */
            ULONG partial = words / 2u;
            for (ULONG i = 0u; i < partial; ++i)
            {
                sim->memory[index + i] &= source[i];
            }
            sim->power_lost = 1u;
            return LX_ERROR;
        }
    }

    sim->write_calls++;
    for (ULONG i = 0u; i < words; ++i)
    {
        ULONG old_word = sim->memory[index + i];
        ULONG new_word = source[i];
        /* 严格遵循 NOR 物理规则：编程只能将 1 清零为 0，企图将 0 改为 1 属于非法写入。 */
        if ((old_word & new_word) != new_word)
        {
            sim->illegal_write_count++;
            return LX_INVALID_WRITE;
        }
        sim->memory[index + i] = new_word;
    }
    return LX_SUCCESS;
}

#ifdef LX_NOR_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
static UINT nor_sim_block_erase(LX_NOR_FLASH *nor_flash, ULONG block, ULONG erase_count)
#else
static UINT nor_sim_block_erase(ULONG block, ULONG erase_count)
#endif
{
    EXAMPLE_UNUSED(erase_count);
#ifdef LX_NOR_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    LX_EX_NOR_SIM *sim = nor_sim_from_cb(nor_flash);
#else
    LX_EX_NOR_SIM *sim = nor_sim_from_cb(NULL);
#endif
    if (sim == NULL || block >= LX_EX_NOR_BLOCKS || sim->power_lost != 0u)
    {
        return LX_ERROR;
    }

    ULONG start = block * LX_EX_NOR_BLOCK_WORDS;
    for (ULONG i = 0u; i < LX_EX_NOR_BLOCK_WORDS; ++i)
    {
        sim->memory[start + i] = LX_ALL_ONES;
    }
    sim->erase_count[block]++;
    sim->erase_calls++;
    return LX_SUCCESS;
}

#ifdef LX_NOR_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
static UINT nor_sim_block_erased_verify(LX_NOR_FLASH *nor_flash, ULONG block)
#else
static UINT nor_sim_block_erased_verify(ULONG block)
#endif
{
#ifdef LX_NOR_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    LX_EX_NOR_SIM *sim = nor_sim_from_cb(nor_flash);
#else
    LX_EX_NOR_SIM *sim = nor_sim_from_cb(NULL);
#endif
    if (sim == NULL || block >= LX_EX_NOR_BLOCKS)
    {
        return LX_ERROR;
    }

    ULONG start = block * LX_EX_NOR_BLOCK_WORDS;
    for (ULONG i = 0u; i < LX_EX_NOR_BLOCK_WORDS; ++i)
    {
        if (sim->memory[start + i] != LX_ALL_ONES)
        {
            return LX_ERROR;
        }
    }
    return LX_SUCCESS;
}

#ifdef LX_NOR_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
static UINT nor_sim_system_error(LX_NOR_FLASH *nor_flash, UINT error_code)
#else
static UINT nor_sim_system_error(UINT error_code)
#endif
{
#ifdef LX_NOR_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    LX_EX_NOR_SIM *sim = nor_sim_from_cb(nor_flash);
#else
    LX_EX_NOR_SIM *sim = nor_sim_from_cb(NULL);
#endif
    if (sim != NULL)
    {
        sim->last_system_error = error_code;
    }
    return LX_ERROR;
}

void lx_ex_nor_sim_reset(LX_EX_NOR_SIM *sim)
{
    if (sim == NULL)
    {
        return;
    }
    memset(sim, 0, sizeof(*sim));
    for (ULONG i = 0u; i < LX_EX_NOR_TOTAL_WORDS; ++i)
    {
        sim->memory[i] = LX_ALL_ONES;
    }
}

void lx_ex_nor_sim_arm_power_loss(LX_EX_NOR_SIM *sim, ULONG fail_on_write)
{
    if (sim == NULL)
    {
        return;
    }
    sim->write_fail_after = fail_on_write;
    sim->write_ops_since_arm = 0u;
    sim->power_lost = 0u;
}

void lx_ex_nor_sim_restore_power(LX_EX_NOR_SIM *sim)
{
    if (sim == NULL)
    {
        return;
    }
    sim->write_fail_after = 0u;
    sim->write_ops_since_arm = 0u;
    sim->power_lost = 0u;
}

UINT lx_ex_nor_sim_raw_write_word(LX_EX_NOR_SIM *sim, ULONG word_offset, ULONG value)
{
    if (sim == NULL || word_offset >= LX_EX_NOR_TOTAL_WORDS)
    {
        return LX_ERROR;
    }
    ULONG old_word = sim->memory[word_offset];
    if ((old_word & value) != value)
    {
        sim->illegal_write_count++;
        return LX_INVALID_WRITE;
    }
    sim->memory[word_offset] = value;
    return LX_SUCCESS;
}

UINT lx_ex_nor_sim_driver_init(LX_NOR_FLASH *nor_flash)
{
    if (nor_flash == NULL)
    {
        return LX_ERROR;
    }
    LX_EX_NOR_SIM *sim = (LX_EX_NOR_SIM *)nor_flash->lx_nor_flash_driver_info_ptr;
    if (sim == NULL)
    {
        return LX_ERROR;
    }
#ifndef LX_NOR_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    g_nor_sim_fallback = sim;
#endif

    nor_flash->lx_nor_flash_base_address = &sim->memory[0];
    nor_flash->lx_nor_flash_total_blocks = LX_EX_NOR_BLOCKS;
    nor_flash->lx_nor_flash_words_per_block = LX_EX_NOR_BLOCK_WORDS;
    nor_flash->lx_nor_flash_sector_buffer = &sim->sector_buf[0];

    nor_flash->lx_nor_flash_driver_read = nor_sim_read;
    nor_flash->lx_nor_flash_driver_write = nor_sim_write;
    nor_flash->lx_nor_flash_driver_block_erase = nor_sim_block_erase;
    nor_flash->lx_nor_flash_driver_block_erased_verify = nor_sim_block_erased_verify;
    nor_flash->lx_nor_flash_driver_system_error = nor_sim_system_error;
    return LX_SUCCESS;
}

#ifdef WCH_FILEX
static UINT fx_lx_nor_transfer(FX_EX_LX_NOR_VOLUME *vol, UINT op, ULONG first, ULONG count,
                               UCHAR *buf)
{
    if (first >= LX_EX_NOR_LOGICAL_SECTORS || count > (LX_EX_NOR_LOGICAL_SECTORS - first))
    {
        return FX_IO_ERROR;
    }

    for (ULONG i = 0u; i < count; ++i)
    {
        ULONG sector = first + i;
        UINT lx_status;
        if (op == FX_DRIVER_RELEASE_SECTORS)
        {
            lx_status = lx_nor_flash_sector_release(&vol->flash, sector);
            if (lx_status == LX_SECTOR_NOT_FOUND)
            {
                lx_status = LX_SUCCESS;
            }
        }
        else
        {
            UCHAR *io_ptr = (((uintptr_t)buf & 3u) != 0u) ? (UCHAR *)vol->staging : buf;
            if (op == FX_DRIVER_READ)
            {
                lx_status = lx_nor_flash_sector_read(&vol->flash, sector, io_ptr);
                if (lx_status == LX_SUCCESS && io_ptr != buf)
                {
                    memcpy(buf, io_ptr, LX_EX_NOR_SECTOR_BYTES);
                }
            }
            else
            {
                if (io_ptr != buf)
                {
                    memcpy(io_ptr, buf, LX_EX_NOR_SECTOR_BYTES);
                }
                lx_status = lx_nor_flash_sector_write(&vol->flash, sector, io_ptr);
            }
            buf += LX_EX_NOR_SECTOR_BYTES;
        }
        if (lx_status != LX_SUCCESS)
        {
            return FX_IO_ERROR;
        }
    }
    return FX_SUCCESS;
}

VOID fx_ex_lx_nor_sim_driver(FX_MEDIA *media_ptr)
{
    FX_EX_LX_NOR_VOLUME *vol = (FX_EX_LX_NOR_VOLUME *)media_ptr->fx_media_driver_info;
    UINT status = FX_SUCCESS;

    if (vol == NULL)
    {
        media_ptr->fx_media_driver_status = FX_IO_ERROR;
        return;
    }

    switch (media_ptr->fx_media_driver_request)
    {
    case FX_DRIVER_INIT:
        media_ptr->fx_media_driver_write_protect = FX_FALSE;
        /* 开启空闲扇区通知，使 FileX 删除/截断文件时自动释放对应 LevelX 扇区。 */
        media_ptr->fx_media_driver_free_sector_update = FX_TRUE;
        break;
    case FX_DRIVER_BOOT_READ:
        status = fx_lx_nor_transfer(vol, FX_DRIVER_READ, 0u, 1u, media_ptr->fx_media_driver_buffer);
        break;
    case FX_DRIVER_BOOT_WRITE:
        status =
            fx_lx_nor_transfer(vol, FX_DRIVER_WRITE, 0u, 1u, media_ptr->fx_media_driver_buffer);
        break;
    case FX_DRIVER_READ:
    case FX_DRIVER_WRITE:
    case FX_DRIVER_RELEASE_SECTORS:
        status = fx_lx_nor_transfer(
            vol, media_ptr->fx_media_driver_request, media_ptr->fx_media_driver_logical_sector,
            media_ptr->fx_media_driver_sectors, media_ptr->fx_media_driver_buffer);
        break;
    case FX_DRIVER_FLUSH:
    case FX_DRIVER_ABORT:
    case FX_DRIVER_UNINIT:
        break;
    default:
        status = FX_IO_ERROR;
        break;
    }

    media_ptr->fx_media_driver_status = status;
}
#endif /* WCH_FILEX */

#endif /* NOR_SIM */

/* ============================================================================
 * 2. 紧凑 RAM 模拟 NAND Flash 驱动实现（含 256B 软件 ECC 与坏块管理）
 * ============================================================================ */
#if defined(WCH_LEVELX_NAND_SIM)

#ifndef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
static LX_EX_NAND_SIM *g_nand_sim_fallback = NULL;
#endif

static LX_EX_NAND_SIM *nand_sim_from_cb(LX_NAND_FLASH *nand_flash)
{
#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    return (LX_EX_NAND_SIM *)nand_flash->lx_nand_flash_driver_info_ptr;
#else
    EXAMPLE_UNUSED(nand_flash);
    return g_nand_sim_fallback;
#endif
}

/** @brief 对单个模拟物理页执行 256 字节分段 ECC 校验，并将纠错结果输出到对齐缓冲。 */
static UINT nand_sim_read_page_with_ecc(LX_NAND_FLASH *nand_flash, LX_EX_NAND_SIM *sim, ULONG block,
                                        ULONG page, UCHAR *main_out)
{
    const LX_EX_NAND_PAGE *phy = &sim->blocks[block].pages[page];
    UCHAR *work_bytes = (UCHAR *)&sim->ecc_work[0];
    UCHAR ecc_copy[LX_EX_NAND_ECC_LEN];

    /* 128 B 紧凑页场景下，尾部 128 B 以 0xFF 填充凑齐 256 B，使全 0xFF 擦除页 ECC 仍为 0xFFFFFF。
     */
    memset(work_bytes, 0xFF, sizeof(sim->ecc_work));
    memcpy(work_bytes, phy->data, LX_EX_NAND_BYTES_PER_PAGE);
    memcpy(ecc_copy, &phy->spare[LX_EX_NAND_ECC_POS], LX_EX_NAND_ECC_LEN);

    for (UINT chunk = 0u; chunk < LX_EX_NAND_ECC_CHUNKS; ++chunk)
    {
        UINT status =
            lx_nand_flash_256byte_ecc_check(work_bytes + (chunk * 256u), &ecc_copy[chunk * 3u]);
        if (status == LX_NAND_ERROR_NOT_CORRECTED)
        {
            sim->ecc_uncorrectable_count++;
            return LX_NAND_ERROR_NOT_CORRECTED;
        }
        if (status == LX_NAND_ERROR_CORRECTED)
        {
            /* 1-bit 错误已在 work_bytes 中就地修复；更新统计后返回已纠正的数据。 */
            sim->ecc_corrected_count++;
            if (nand_flash != NULL)
            {
                nand_flash->lx_nand_flash_page_corrections++;
                nand_flash->lx_nand_flash_last_block_correction = block;
                nand_flash->lx_nand_flash_last_page_correction = page;
            }
        }
    }

    if (main_out != NULL)
    {
        memcpy(main_out, work_bytes, LX_EX_NAND_BYTES_PER_PAGE);
    }
    return LX_SUCCESS;
}

#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
static UINT nand_sim_read(LX_NAND_FLASH *nand_flash, ULONG block, ULONG page, ULONG *destination,
                          ULONG words)
#else
static UINT nand_sim_read(ULONG block, ULONG page, ULONG *destination, ULONG words)
#endif
{
#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(nand_flash);
    LX_NAND_FLASH *cb = nand_flash;
#else
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(NULL);
    LX_NAND_FLASH *cb = NULL;
#endif
    if (sim == NULL || destination == NULL || block >= LX_EX_NAND_BLOCKS ||
        page >= LX_EX_NAND_PAGES_PER_BLOCK || words > LX_EX_NAND_WORDS_PER_PAGE)
    {
        return LX_ERROR;
    }

    sim->page_reads++;
    UINT status = nand_sim_read_page_with_ecc(cb, sim, block, page, NULL);
    if (status != LX_SUCCESS)
    {
        return status;
    }
    memcpy(destination, sim->ecc_work, words * sizeof(ULONG));
    return LX_SUCCESS;
}

#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
static UINT nand_sim_write(LX_NAND_FLASH *nand_flash, ULONG block, ULONG page, ULONG *source,
                           ULONG words)
#else
static UINT nand_sim_write(ULONG block, ULONG page, ULONG *source, ULONG words)
#endif
{
#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(nand_flash);
#else
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(NULL);
#endif
    if (sim == NULL || source == NULL || block >= LX_EX_NAND_BLOCKS ||
        page >= LX_EX_NAND_PAGES_PER_BLOCK || words > LX_EX_NAND_WORDS_PER_PAGE)
    {
        return LX_ERROR;
    }

    LX_EX_NAND_PAGE *phy = &sim->blocks[block].pages[page];
    for (ULONG i = 0u; i < words; ++i)
    {
        if ((phy->data[i] & source[i]) != source[i])
        {
            return LX_INVALID_WRITE;
        }
        phy->data[i] = source[i];
    }

    /* 对整页按 256 B 分段计算 3 字节软件 ECC（不足 256 B 时高位补 0xFF），并写入 spare ECC 区。 */
    UCHAR *work_bytes = (UCHAR *)&sim->ecc_work[0];
    UCHAR new_ecc[LX_EX_NAND_ECC_LEN];
    memset(work_bytes, 0xFF, sizeof(sim->ecc_work));
    memcpy(work_bytes, phy->data, LX_EX_NAND_BYTES_PER_PAGE);
    for (UINT chunk = 0u; chunk < LX_EX_NAND_ECC_CHUNKS; ++chunk)
    {
        lx_nand_flash_256byte_ecc_compute(work_bytes + (chunk * 256u), &new_ecc[chunk * 3u]);
    }
    for (UINT i = 0u; i < LX_EX_NAND_ECC_LEN; ++i)
    {
        UCHAR *dst = &phy->spare[LX_EX_NAND_ECC_POS + i];
        if (((*dst) & new_ecc[i]) != new_ecc[i])
        {
            return LX_INVALID_WRITE;
        }
        *dst = new_ecc[i];
    }

    sim->page_writes++;
    return LX_SUCCESS;
}

#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
static UINT nand_sim_block_erase(LX_NAND_FLASH *nand_flash, ULONG block, ULONG erase_count)
#else
static UINT nand_sim_block_erase(ULONG block, ULONG erase_count)
#endif
{
    EXAMPLE_UNUSED(erase_count);
#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(nand_flash);
#else
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(NULL);
#endif
    if (sim == NULL || block >= LX_EX_NAND_BLOCKS)
    {
        return LX_ERROR;
    }

    memset(&sim->blocks[block], 0xFF, sizeof(sim->blocks[block]));
    sim->erase_count[block]++;
    sim->block_erases++;
    return LX_SUCCESS;
}

#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
static UINT nand_sim_block_erased_verify(LX_NAND_FLASH *nand_flash, ULONG block)
#else
static UINT nand_sim_block_erased_verify(ULONG block)
#endif
{
#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(nand_flash);
#else
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(NULL);
#endif
    if (sim == NULL || block >= LX_EX_NAND_BLOCKS)
    {
        return LX_ERROR;
    }

    const UCHAR *bytes = (const UCHAR *)&sim->blocks[block];
    for (size_t i = 0u; i < sizeof(sim->blocks[block]); ++i)
    {
        if (bytes[i] != 0xFFu)
        {
            return LX_ERROR;
        }
    }
    return LX_SUCCESS;
}

#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
static UINT nand_sim_page_erased_verify(LX_NAND_FLASH *nand_flash, ULONG block, ULONG page)
#else
static UINT nand_sim_page_erased_verify(ULONG block, ULONG page)
#endif
{
#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(nand_flash);
#else
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(NULL);
#endif
    if (sim == NULL || block >= LX_EX_NAND_BLOCKS || page >= LX_EX_NAND_PAGES_PER_BLOCK)
    {
        return LX_ERROR;
    }

    const ULONG *words = &sim->blocks[block].pages[page].data[0];
    for (ULONG i = 0u; i < LX_EX_NAND_WORDS_PER_PAGE; ++i)
    {
        if (words[i] != LX_ALL_ONES)
        {
            return LX_ERROR;
        }
    }
    return LX_SUCCESS;
}

#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
static UINT nand_sim_block_status_get(LX_NAND_FLASH *nand_flash, ULONG block, UCHAR *bad_block_flag)
#else
static UINT nand_sim_block_status_get(ULONG block, UCHAR *bad_block_flag)
#endif
{
#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(nand_flash);
#else
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(NULL);
#endif
    if (sim == NULL || bad_block_flag == NULL || block >= LX_EX_NAND_BLOCKS)
    {
        return LX_ERROR;
    }
    *bad_block_flag = sim->blocks[block].pages[0].spare[LX_EX_NAND_BAD_BLOCK_POS];
    return LX_SUCCESS;
}

#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
static UINT nand_sim_block_status_set(LX_NAND_FLASH *nand_flash, ULONG block, UCHAR bad_block_flag)
#else
static UINT nand_sim_block_status_set(ULONG block, UCHAR bad_block_flag)
#endif
{
#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(nand_flash);
#else
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(NULL);
#endif
    if (sim == NULL || block >= LX_EX_NAND_BLOCKS)
    {
        return LX_ERROR;
    }
    sim->blocks[block].pages[0].spare[LX_EX_NAND_BAD_BLOCK_POS] = bad_block_flag;
    return LX_SUCCESS;
}

#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
static UINT nand_sim_extra_bytes_get(LX_NAND_FLASH *nand_flash, ULONG block, ULONG page,
                                     UCHAR *destination, UINT size)
#else
static UINT nand_sim_extra_bytes_get(ULONG block, ULONG page, UCHAR *destination, UINT size)
#endif
{
#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(nand_flash);
#else
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(NULL);
#endif
    if (sim == NULL || destination == NULL || block >= LX_EX_NAND_BLOCKS ||
        page >= LX_EX_NAND_PAGES_PER_BLOCK || size > LX_EX_NAND_SPARE_BYTES)
    {
        return LX_ERROR;
    }
    memcpy(destination, sim->blocks[block].pages[page].spare, size);
    return LX_SUCCESS;
}

#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
static UINT nand_sim_extra_bytes_set(LX_NAND_FLASH *nand_flash, ULONG block, ULONG page,
                                     UCHAR *source, UINT size)
#else
static UINT nand_sim_extra_bytes_set(ULONG block, ULONG page, UCHAR *source, UINT size)
#endif
{
#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(nand_flash);
#else
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(NULL);
#endif
    if (sim == NULL || source == NULL || block >= LX_EX_NAND_BLOCKS ||
        page >= LX_EX_NAND_PAGES_PER_BLOCK || size > LX_EX_NAND_SPARE_BYTES)
    {
        return LX_ERROR;
    }

    UCHAR *dst = sim->blocks[block].pages[page].spare;
    /* 仅写入 ECC 之前的 Spare 元数据区，ECC 区由写主数据区时自动重新计算并编程。 */
    UINT meta_limit = (size < LX_EX_NAND_ECC_POS) ? size : LX_EX_NAND_ECC_POS;
    for (UINT i = 0u; i < meta_limit; ++i)
    {
        if ((dst[i] & source[i]) != source[i])
        {
            return LX_INVALID_WRITE;
        }
        dst[i] = source[i];
    }
    return LX_SUCCESS;
}

#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
static UINT nand_sim_system_error(LX_NAND_FLASH *nand_flash, UINT error_code, ULONG block,
                                  ULONG page)
#else
static UINT nand_sim_system_error(UINT error_code, ULONG block, ULONG page)
#endif
{
    EXAMPLE_UNUSED(block);
    EXAMPLE_UNUSED(page);
#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(nand_flash);
#else
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(NULL);
#endif
    if (sim != NULL)
    {
        sim->last_system_error = error_code;
    }
    return LX_ERROR;
}

#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
static UINT nand_sim_pages_read(LX_NAND_FLASH *nand_flash, ULONG block, ULONG page,
                                UCHAR *main_buffer, UCHAR *spare_buffer, ULONG pages)
#else
static UINT nand_sim_pages_read(ULONG block, ULONG page, UCHAR *main_buffer, UCHAR *spare_buffer,
                                ULONG pages)
#endif
{
#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(nand_flash);
    LX_NAND_FLASH *cb = nand_flash;
#else
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(NULL);
    LX_NAND_FLASH *cb = NULL;
#endif
    if (sim == NULL || block >= LX_EX_NAND_BLOCKS || pages > LX_EX_NAND_PAGES_PER_BLOCK ||
        page > (LX_EX_NAND_PAGES_PER_BLOCK - pages))
    {
        return LX_ERROR;
    }

    for (ULONG i = 0u; i < pages; ++i)
    {
        if (main_buffer != NULL)
        {
            sim->page_reads++;
            UINT status = nand_sim_read_page_with_ecc(
                cb, sim, block, page + i, main_buffer + (i * LX_EX_NAND_BYTES_PER_PAGE));
            if (status != LX_SUCCESS)
            {
                return status;
            }
        }
        if (spare_buffer != NULL)
        {
            memcpy(spare_buffer + (i * LX_EX_NAND_SPARE_BYTES),
                   sim->blocks[block].pages[page + i].spare, LX_EX_NAND_SPARE_BYTES);
        }
    }
    return LX_SUCCESS;
}

#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
static UINT nand_sim_pages_write(LX_NAND_FLASH *nand_flash, ULONG block, ULONG page,
                                 UCHAR *main_buffer, UCHAR *spare_buffer, ULONG pages)
#else
static UINT nand_sim_pages_write(ULONG block, ULONG page, UCHAR *main_buffer, UCHAR *spare_buffer,
                                 ULONG pages)
#endif
{
#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(nand_flash);
#else
    LX_EX_NAND_SIM *sim = nand_sim_from_cb(NULL);
#endif
    if (sim == NULL || main_buffer == NULL || spare_buffer == NULL || block >= LX_EX_NAND_BLOCKS ||
        pages > LX_EX_NAND_PAGES_PER_BLOCK || page > (LX_EX_NAND_PAGES_PER_BLOCK - pages))
    {
        return LX_ERROR;
    }

    for (ULONG i = 0u; i < pages; ++i)
    {
        UINT status;
#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
        status = nand_sim_extra_bytes_set(nand_flash, block, page + i,
                                          spare_buffer + (i * LX_EX_NAND_SPARE_BYTES),
                                          LX_EX_NAND_SPARE_BYTES);
#else
        status = nand_sim_extra_bytes_set(
            block, page + i, spare_buffer + (i * LX_EX_NAND_SPARE_BYTES), LX_EX_NAND_SPARE_BYTES);
#endif
        if (status != LX_SUCCESS)
        {
            return status;
        }

        /* 若上层传入的 main_buffer 非 4 字节对齐，先通过对齐缓冲中转再写入。 */
        const UCHAR *src_bytes = main_buffer + (i * LX_EX_NAND_BYTES_PER_PAGE);
        ULONG *src_words;
        if (((uintptr_t)src_bytes & 3u) != 0u)
        {
            memcpy(sim->ecc_work, src_bytes, LX_EX_NAND_BYTES_PER_PAGE);
            src_words = sim->ecc_work;
        }
        else
        {
            src_words = (ULONG *)(uintptr_t)src_bytes;
        }

#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
        status = nand_sim_write(nand_flash, block, page + i, src_words, LX_EX_NAND_WORDS_PER_PAGE);
#else
        status = nand_sim_write(block, page + i, src_words, LX_EX_NAND_WORDS_PER_PAGE);
#endif
        if (status != LX_SUCCESS)
        {
            return status;
        }
    }
    return LX_SUCCESS;
}

#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
static UINT nand_sim_pages_copy(LX_NAND_FLASH *nand_flash, ULONG source_block, ULONG source_page,
                                ULONG destination_block, ULONG destination_page, ULONG pages,
                                UCHAR *data_buffer)
#else
static UINT nand_sim_pages_copy(ULONG source_block, ULONG source_page, ULONG destination_block,
                                ULONG destination_page, ULONG pages, UCHAR *data_buffer)
#endif
{
    if (data_buffer == NULL)
    {
        return LX_ERROR;
    }

    UCHAR *spare_buf = data_buffer + LX_EX_NAND_BYTES_PER_PAGE;
    for (ULONG i = 0u; i < pages; ++i)
    {
        UINT status;
#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
        status = nand_sim_pages_read(nand_flash, source_block, source_page + i, data_buffer,
                                     spare_buf, 1u);
#else
        status = nand_sim_pages_read(source_block, source_page + i, data_buffer, spare_buf, 1u);
#endif
        if (status != LX_SUCCESS && status != LX_NAND_ERROR_CORRECTED)
        {
            return status;
        }

#ifdef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
        status = nand_sim_pages_write(nand_flash, destination_block, destination_page + i,
                                      data_buffer, spare_buf, 1u);
#else
        status = nand_sim_pages_write(destination_block, destination_page + i, data_buffer,
                                      spare_buf, 1u);
#endif
        if (status != LX_SUCCESS)
        {
            return status;
        }
    }
    return LX_SUCCESS;
}

void lx_ex_nand_sim_reset(LX_EX_NAND_SIM *sim)
{
    if (sim == NULL)
    {
        return;
    }
    memset(sim, 0, sizeof(*sim));
    memset(sim->blocks, 0xFF, sizeof(sim->blocks));
}

void lx_ex_nand_sim_mark_bad_block(LX_EX_NAND_SIM *sim, ULONG block)
{
    if (sim == NULL || block >= LX_EX_NAND_BLOCKS)
    {
        return;
    }
    sim->blocks[block].pages[0].spare[LX_EX_NAND_BAD_BLOCK_POS] = LX_NAND_BAD_BLOCK;
}

void lx_ex_nand_sim_inject_bit_flip(LX_EX_NAND_SIM *sim, ULONG block, ULONG page, ULONG byte_offset,
                                    UINT bit_index)
{
    if (sim == NULL || block >= LX_EX_NAND_BLOCKS || page >= LX_EX_NAND_PAGES_PER_BLOCK ||
        byte_offset >= LX_EX_NAND_BYTES_PER_PAGE || bit_index >= 8u)
    {
        return;
    }
    UCHAR *raw = (UCHAR *)&sim->blocks[block].pages[page].data[0];
    raw[byte_offset] ^= (UCHAR)(1u << bit_index);
}

UINT lx_ex_nand_sim_driver_init(LX_NAND_FLASH *nand_flash)
{
    if (nand_flash == NULL)
    {
        return LX_ERROR;
    }
    LX_EX_NAND_SIM *sim = (LX_EX_NAND_SIM *)nand_flash->lx_nand_flash_driver_info_ptr;
    if (sim == NULL)
    {
        return LX_ERROR;
    }
#ifndef LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE
    g_nand_sim_fallback = sim;
#endif

    nand_flash->lx_nand_flash_total_blocks = LX_EX_NAND_BLOCKS;
    nand_flash->lx_nand_flash_pages_per_block = LX_EX_NAND_PAGES_PER_BLOCK;
    nand_flash->lx_nand_flash_bytes_per_page = LX_EX_NAND_BYTES_PER_PAGE;

    nand_flash->lx_nand_flash_spare_data1_offset = LX_EX_NAND_SPARE_DATA1_OFFSET;
    nand_flash->lx_nand_flash_spare_data1_length = LX_EX_NAND_SPARE_DATA1_LEN;
    nand_flash->lx_nand_flash_spare_data2_offset = LX_EX_NAND_SPARE_DATA2_OFFSET;
    nand_flash->lx_nand_flash_spare_data2_length = LX_EX_NAND_SPARE_DATA2_LEN;
    nand_flash->lx_nand_flash_spare_total_length = LX_EX_NAND_SPARE_BYTES;

    nand_flash->lx_nand_flash_driver_read = nand_sim_read;
    nand_flash->lx_nand_flash_driver_write = nand_sim_write;
    nand_flash->lx_nand_flash_driver_block_erase = nand_sim_block_erase;
    nand_flash->lx_nand_flash_driver_block_erased_verify = nand_sim_block_erased_verify;
    nand_flash->lx_nand_flash_driver_page_erased_verify = nand_sim_page_erased_verify;
    nand_flash->lx_nand_flash_driver_block_status_get = nand_sim_block_status_get;
    nand_flash->lx_nand_flash_driver_block_status_set = nand_sim_block_status_set;
    nand_flash->lx_nand_flash_driver_extra_bytes_get = nand_sim_extra_bytes_get;
    nand_flash->lx_nand_flash_driver_extra_bytes_set = nand_sim_extra_bytes_set;
    nand_flash->lx_nand_flash_driver_system_error = nand_sim_system_error;

    nand_flash->lx_nand_flash_driver_pages_read = nand_sim_pages_read;
    nand_flash->lx_nand_flash_driver_pages_write = nand_sim_pages_write;
    nand_flash->lx_nand_flash_driver_pages_copy = nand_sim_pages_copy;
    return LX_SUCCESS;
}

#ifdef WCH_FILEX
static UINT fx_lx_nand_transfer(FX_EX_LX_NAND_VOLUME *vol, UINT op, ULONG first, ULONG count,
                                UCHAR *buf)
{
    if (first >= LX_EX_NAND_LOGICAL_SECTORS || count > (LX_EX_NAND_LOGICAL_SECTORS - first))
    {
        return FX_IO_ERROR;
    }

    for (ULONG i = 0u; i < count; ++i)
    {
        ULONG sector = first + i;
        UINT lx_status;
        if (op == FX_DRIVER_RELEASE_SECTORS)
        {
            lx_status = lx_nand_flash_sector_release(&vol->flash, sector);
            if (lx_status == LX_SECTOR_NOT_FOUND)
            {
                lx_status = LX_SUCCESS;
            }
        }
        else
        {
            UCHAR *io_ptr = (((uintptr_t)buf & 3u) != 0u) ? (UCHAR *)vol->staging : buf;
            if (op == FX_DRIVER_READ)
            {
                lx_status = lx_nand_flash_sector_read(&vol->flash, sector, io_ptr);
                if (lx_status == LX_SUCCESS && io_ptr != buf)
                {
                    memcpy(buf, io_ptr, LX_EX_NAND_BYTES_PER_PAGE);
                }
            }
            else
            {
                if (io_ptr != buf)
                {
                    memcpy(io_ptr, buf, LX_EX_NAND_BYTES_PER_PAGE);
                }
                lx_status = lx_nand_flash_sector_write(&vol->flash, sector, io_ptr);
            }
            buf += LX_EX_NAND_BYTES_PER_PAGE;
        }
        if (lx_status != LX_SUCCESS)
        {
            return FX_IO_ERROR;
        }
    }
    return FX_SUCCESS;
}

VOID fx_ex_lx_nand_sim_driver(FX_MEDIA *media_ptr)
{
    FX_EX_LX_NAND_VOLUME *vol = (FX_EX_LX_NAND_VOLUME *)media_ptr->fx_media_driver_info;
    UINT status = FX_SUCCESS;

    if (vol == NULL)
    {
        media_ptr->fx_media_driver_status = FX_IO_ERROR;
        return;
    }

    switch (media_ptr->fx_media_driver_request)
    {
    case FX_DRIVER_INIT:
        media_ptr->fx_media_driver_write_protect = FX_FALSE;
        media_ptr->fx_media_driver_free_sector_update = FX_TRUE;
        break;
    case FX_DRIVER_BOOT_READ:
        status =
            fx_lx_nand_transfer(vol, FX_DRIVER_READ, 0u, 1u, media_ptr->fx_media_driver_buffer);
        break;
    case FX_DRIVER_BOOT_WRITE:
        status =
            fx_lx_nand_transfer(vol, FX_DRIVER_WRITE, 0u, 1u, media_ptr->fx_media_driver_buffer);
        break;
    case FX_DRIVER_READ:
    case FX_DRIVER_WRITE:
    case FX_DRIVER_RELEASE_SECTORS:
        status = fx_lx_nand_transfer(
            vol, media_ptr->fx_media_driver_request, media_ptr->fx_media_driver_logical_sector,
            media_ptr->fx_media_driver_sectors, media_ptr->fx_media_driver_buffer);
        break;
    case FX_DRIVER_FLUSH:
    case FX_DRIVER_ABORT:
    case FX_DRIVER_UNINIT:
        break;
    default:
        status = FX_IO_ERROR;
        break;
    }

    media_ptr->fx_media_driver_status = status;
}
#endif /* WCH_FILEX */

#endif /* WCH_LEVELX_NAND_SIM */
