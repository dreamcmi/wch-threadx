/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief USBX MSC Flash 磁盘示例：块存储驱动抽象层 + 4 KiB 擦除块 NOR 模拟后端。
 * @details 本示例将 USBX MSC 协议回调与底层块存储驱动（ux_msc_flash_ops_t）解耦：
 *          - 默认后端为严格遵循 NOR Flash 物理特性的 4 KiB 擦除块内存模拟器
 *            （初始全 0xFF、强制“仅允许 1->0 编程，0->1 必须先整块擦除”并记录各块擦除次数）；
 *          - 接入真实外部 SPI NOR（如 W25Q16 / WCH_NOR_DRIVER）或 QSPI Flash 时，
 *            仅需替换 g_flash_ops 指向的函数表，无需改动任何 USBX MSC 协议代码。
 */
#include "ux_example_common.h"
#include "ux_device_class_storage.h"

#define TAG "UX_MSC_FLASH"

enum
{
    MSC_FL_EP_OUT = 0x01u,
    MSC_FL_EP_IN = 0x82u,
    MSC_FL_CONFIG_TOTAL_LEN = 32u,
    FLASH_SECTOR_SIZE = 512u,
    FLASH_ERASE_BLOCK_SIZE = 4096u,
    FLASH_SECTORS_PER_BLOCK = FLASH_ERASE_BLOCK_SIZE / FLASH_SECTOR_SIZE,
#ifdef WCH_USBX_H417
    FLASH_BLOCK_COUNT = 8u, /* 32 KiB = 8 个 4 KiB 物理擦除块 = 64 扇区 */
    MSC_FL_POOL_SIZE = 16384u,
#else
    FLASH_BLOCK_COUNT = 2u, /* 8 KiB = 2 个 4 KiB 物理擦除块 = 16 扇区（适配 V317 32 KiB SRAM） */
    MSC_FL_POOL_SIZE = 8192u,
#endif
    FLASH_SECTOR_COUNT = FLASH_BLOCK_COUNT * FLASH_SECTORS_PER_BLOCK,
    FLASH_TOTAL_BYTES = FLASH_BLOCK_COUNT * FLASH_ERASE_BLOCK_SIZE,
};

/** @brief 块存储介质驱动接口：解耦 USBX MSC 与物理 NOR/QSPI Flash 驱动。 */
typedef struct ux_msc_flash_ops
{
    ULONG sector_size;
    ULONG sector_count;
    ULONG erase_block_size;
    UINT (*init)(void);
    UINT (*read_sectors)(ULONG lba, ULONG count, UCHAR *buf);
    UINT (*write_sectors)(ULONG lba, ULONG count, const UCHAR *buf);
    UINT (*erase_block)(ULONG block_index);
    UINT (*sync)(void);
} ux_msc_flash_ops_t;

/* clang-format off */
#define MSC_FL_CONFIG_DESC(bulk_mps)                                                               \
    UX_EX_CONFIG_DESC(MSC_FL_CONFIG_TOTAL_LEN, 1u, 1u, 0u, 0x80u, 50u),                            \
    UX_EX_INTERFACE_DESC(0u, 0u, 2u, UX_SLAVE_CLASS_STORAGE_CLASS,                                 \
                         UX_SLAVE_CLASS_STORAGE_SUBCLASS_SCSI,                                     \
                         UX_SLAVE_CLASS_STORAGE_PROTOCOL_BO, 0u),                                  \
    UX_EX_ENDPOINT_DESC(MSC_FL_EP_OUT, UX_BULK_ENDPOINT, (bulk_mps), 0u),                          \
    UX_EX_ENDPOINT_DESC(MSC_FL_EP_IN, UX_BULK_ENDPOINT, (bulk_mps), 0u)

#ifdef WCH_USBX_FS
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE21u, 0x0100u, 1u, 2u, 3u, 1u),
    MSC_FL_CONFIG_DESC(64u),
};
#else
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE21u, 0x0100u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0x00u, 0x00u, 0x00u, 1u),
    MSC_FL_CONFIG_DESC(64u),
};

static UCHAR g_hs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE21u, 0x0100u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0x00u, 0x00u, 0x00u, 1u),
    MSC_FL_CONFIG_DESC(512u),
};
#endif

static UCHAR g_string_framework[] =
    "\x09\x04\x01\x03" "WCH"
    "\x09\x04\x02\x17" "WCH USBX MSC Flash Disk"
    "\x09\x04\x03\x0c" "WCHFLS000100";
/* clang-format on */

static UCHAR g_msc_vendor_id[] = "WCH     ";
static UCHAR g_msc_product_id[] = "USBX Flash Disk ";
static UCHAR g_msc_product_rev[] = "0100";
static UCHAR g_msc_product_serial[] = "WCH-USBX-FLASHDK-001";

static UX_EX_POOL_ATTR UCHAR g_ux_pool[MSC_FL_POOL_SIZE];

/* ---------- 默认后端：4 KiB 擦除块 NOR Flash 物理几何模拟器 ---------- */

static _Alignas(4) UCHAR g_nor_sim_mem[FLASH_TOTAL_BYTES];
static _Alignas(4) UCHAR g_nor_rmw_buf[FLASH_ERASE_BLOCK_SIZE];
static ULONG g_nor_erase_counts[FLASH_BLOCK_COUNT];
static volatile ULONG g_nor_total_erases;
static volatile ULONG g_nor_total_io;
static volatile UINT g_msc_active;

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[UX_EX_STACK_SMALL];

/** @brief 擦除指定 4 KiB NOR 物理块（全部置 0xFF 并递增擦除计数）。 */
static UINT nor_sim_erase_block(ULONG block_index)
{
    if (block_index >= FLASH_BLOCK_COUNT)
    {
        return UX_INVALID_PARAMETER;
    }
    memset(&g_nor_sim_mem[block_index * FLASH_ERASE_BLOCK_SIZE], 0xFF, FLASH_ERASE_BLOCK_SIZE);
    ++g_nor_erase_counts[block_index];
    ++g_nor_total_erases;
    return UX_SUCCESS;
}

/** @brief 严格校验 NOR 编程约束：仅允许位 1->0，若存在 0->1 违规则返回错误。 */
static UINT nor_sim_program_range(ULONG byte_offset, const UCHAR *src, ULONG len)
{
    if (byte_offset > FLASH_TOTAL_BYTES || len > (FLASH_TOTAL_BYTES - byte_offset))
    {
        return UX_INVALID_PARAMETER;
    }
    for (ULONG i = 0u; i < len; ++i)
    {
        UCHAR old_val = g_nor_sim_mem[byte_offset + i];
        UCHAR new_val = src[i];
        /* NOR Flash 物理规则：未擦除前只能把 1 写为 0（old & new 必须等于 new）。 */
        if ((UCHAR)(old_val & new_val) != new_val)
        {
            return UX_ERROR;
        }
        g_nor_sim_mem[byte_offset + i] = new_val;
    }
    return UX_SUCCESS;
}

static UINT nor_sim_init(void)
{
    memset(g_nor_erase_counts, 0, sizeof(g_nor_erase_counts));
    g_nor_total_erases = 0u;
    for (ULONG b = 0u; b < FLASH_BLOCK_COUNT; ++b)
    {
        UINT status = nor_sim_erase_block(b);
        if (status != UX_SUCCESS)
        {
            return status;
        }
    }
    return UX_SUCCESS;
}

static UINT nor_sim_read_sectors(ULONG lba, ULONG count, UCHAR *buf)
{
    if (lba >= FLASH_SECTOR_COUNT || count > (FLASH_SECTOR_COUNT - lba))
    {
        return UX_INVALID_PARAMETER;
    }
    memcpy(buf, &g_nor_sim_mem[lba * FLASH_SECTOR_SIZE], count * FLASH_SECTOR_SIZE);
    return UX_SUCCESS;
}

/** @brief 写入逻辑扇区：若目标区域存在 0->1 位翻转，自动按 4 KiB 块执行读-改-擦-写（RMW）。 */
static UINT nor_sim_write_sectors(ULONG lba, ULONG count, const UCHAR *buf)
{
    if (lba >= FLASH_SECTOR_COUNT || count > (FLASH_SECTOR_COUNT - lba))
    {
        return UX_INVALID_PARAMETER;
    }

    ULONG remain = count;
    ULONG cur_lba = lba;
    const UCHAR *src = buf;

    while (remain > 0u)
    {
        ULONG blk = cur_lba / FLASH_SECTORS_PER_BLOCK;
        ULONG sec_in_blk = cur_lba % FLASH_SECTORS_PER_BLOCK;
        ULONG chunk = FLASH_SECTORS_PER_BLOCK - sec_in_blk;
        if (chunk > remain)
        {
            chunk = remain;
        }

        ULONG byte_off = blk * FLASH_ERASE_BLOCK_SIZE + sec_in_blk * FLASH_SECTOR_SIZE;
        ULONG byte_len = chunk * FLASH_SECTOR_SIZE;

        /* 先检测本次写入是否需要把任意位从 0 改为 1；不需要则直接原地编程省去擦除。 */
        UINT need_erase = 0u;
        for (ULONG i = 0u; i < byte_len; ++i)
        {
            if ((UCHAR)(g_nor_sim_mem[byte_off + i] & src[i]) != src[i])
            {
                need_erase = 1u;
                break;
            }
        }

        if (!need_erase)
        {
            UINT st = nor_sim_program_range(byte_off, src, byte_len);
            if (st != UX_SUCCESS)
            {
                return st;
            }
        }
        else
        {
            /* 读出整块 4 KiB -> 合并目标扇区 -> 擦除物理块 -> 重新整块编程。 */
            ULONG blk_base = blk * FLASH_ERASE_BLOCK_SIZE;
            memcpy(g_nor_rmw_buf, &g_nor_sim_mem[blk_base], FLASH_ERASE_BLOCK_SIZE);
            memcpy(&g_nor_rmw_buf[sec_in_blk * FLASH_SECTOR_SIZE], src, byte_len);

            UINT st = nor_sim_erase_block(blk);
            if (st != UX_SUCCESS)
            {
                return st;
            }
            st = nor_sim_program_range(blk_base, g_nor_rmw_buf, FLASH_ERASE_BLOCK_SIZE);
            if (st != UX_SUCCESS)
            {
                return st;
            }
        }

        cur_lba += chunk;
        remain -= chunk;
        src += byte_len;
    }
    return UX_SUCCESS;
}

static UINT nor_sim_sync(void)
{
    return UX_SUCCESS;
}

/* 可无缝替换为外部 SPI NOR（如 W25Q16 / WCH_NOR_DRIVER）或 QSPI Flash 驱动实现。 */
static const ux_msc_flash_ops_t g_nor_sim_ops = {
    .sector_size = FLASH_SECTOR_SIZE,
    .sector_count = FLASH_SECTOR_COUNT,
    .erase_block_size = FLASH_ERASE_BLOCK_SIZE,
    .init = nor_sim_init,
    .read_sectors = nor_sim_read_sectors,
    .write_sectors = nor_sim_write_sectors,
    .erase_block = nor_sim_erase_block,
    .sync = nor_sim_sync,
};

static const ux_msc_flash_ops_t *g_flash_ops = &g_nor_sim_ops;

/** @brief 经由块存储写接口预格式化 FAT12 文件系统（含 FLASH.TXT），验证擦写链路。 */
static void flash_disk_format_fat12(void)
{
    static const char k_flash_info[] = "WCH ThreadX USBX MSC Flash Disk\r\n"
                                       "4 KiB erase-block NOR Flash abstraction layer.\r\n";
    ULONG file_len = (ULONG)(sizeof(k_flash_info) - 1u);
    static _Alignas(4) UCHAR sec[FLASH_SECTOR_SIZE];

    /* LBA 0: FAT12 BPB */
    memset(sec, 0, sizeof(sec));
    sec[0] = 0xEBu;
    sec[1] = 0x3Cu;
    sec[2] = 0x90u;
    memcpy(&sec[3], "MSDOS5.0", 8u);
    sec[11] = (UCHAR)(FLASH_SECTOR_SIZE & 0xFFu);
    sec[12] = (UCHAR)((FLASH_SECTOR_SIZE >> 8) & 0xFFu);
    sec[13] = 1u;
    sec[14] = 1u;
    sec[16] = 1u;
    sec[17] = 16u;
    sec[19] = (UCHAR)(g_flash_ops->sector_count & 0xFFu);
    sec[20] = (UCHAR)((g_flash_ops->sector_count >> 8) & 0xFFu);
    sec[21] = 0xF8u;
    sec[22] = 1u;
    sec[24] = 1u;
    sec[26] = 1u;
    sec[38] = 0x29u;
    sec[39] = 0x21u;
    sec[40] = 0x04u;
    sec[41] = 0x26u;
    sec[42] = 0x20u;
    memcpy(&sec[43], "WCH FLASHDK", 11u);
    memcpy(&sec[54], "FAT12   ", 8u);
    sec[510] = 0x55u;
    sec[511] = 0xAAu;
    EXAMPLE_CHECK(g_flash_ops->write_sectors(0u, 1u, sec));

    /* LBA 1: FAT12 表 */
    memset(sec, 0, sizeof(sec));
    sec[0] = 0xF8u;
    sec[1] = 0xFFu;
    sec[2] = 0xFFu;
    sec[3] = 0xFFu;
    sec[4] = 0x0Fu;
    EXAMPLE_CHECK(g_flash_ops->write_sectors(1u, 1u, sec));

    /* LBA 2: 根目录（卷标 + FLASH.TXT） */
    memset(sec, 0, sizeof(sec));
    memcpy(&sec[0], "WCH FLASHDK", 11u);
    sec[11] = 0x08u;
    memcpy(&sec[32], "FLASH   TXT", 11u);
    sec[32 + 11] = 0x20u;
    sec[32 + 26] = 2u;
    sec[32 + 28] = (UCHAR)(file_len & 0xFFu);
    sec[32 + 29] = (UCHAR)((file_len >> 8) & 0xFFu);
    EXAMPLE_CHECK(g_flash_ops->write_sectors(2u, 1u, sec));

    /* LBA 3: Cluster 2 内容 */
    memset(sec, 0, sizeof(sec));
    memcpy(sec, k_flash_info, file_len);
    EXAMPLE_CHECK(g_flash_ops->write_sectors(3u, 1u, sec));
    EXAMPLE_CHECK(g_flash_ops->sync());
}

/* ---------- USBX MSC 协议回调（仅依赖 ux_msc_flash_ops_t） ---------- */

static void msc_fl_activate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    g_msc_active = 1u;
    ux_example_state_notify(UX_DEVICE_CONFIGURED);
    EXAMPLE_LOG_INFO(TAG, "MSC Flash Disk activated (%lu sectors, erase_blk=%lu B)",
                     g_flash_ops->sector_count, g_flash_ops->erase_block_size);
}

static void msc_fl_deactivate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    g_msc_active = 0u;
    EXAMPLE_LOG_INFO(TAG, "MSC Flash Disk deactivated");
}

static UINT msc_fl_media_status(VOID *storage, ULONG lun, ULONG media_id, ULONG *media_status)
{
    EXAMPLE_UNUSED(storage);
    EXAMPLE_UNUSED(lun);
    EXAMPLE_UNUSED(media_id);
    if (media_status != NULL)
    {
        *media_status = UX_SLAVE_CLASS_STORAGE_SENSE_KEY_NO_SENSE;
    }
    return UX_SUCCESS;
}

static UINT msc_fl_media_read(VOID *storage, ULONG lun, UCHAR *data_pointer, ULONG number_blocks,
                              ULONG lba, ULONG *media_status)
{
    EXAMPLE_UNUSED(storage);
    EXAMPLE_UNUSED(lun);

    UINT status = g_flash_ops->read_sectors(lba, number_blocks, data_pointer);
    if (status != UX_SUCCESS)
    {
        if (media_status != NULL)
        {
            *media_status = UX_DEVICE_CLASS_STORAGE_SENSE_STATUS(
                UX_SLAVE_CLASS_STORAGE_SENSE_KEY_MEDIUM_ERROR, 0x11u, 0x00u);
        }
        return UX_ERROR;
    }

    g_nor_total_io += number_blocks;
    example_platform_heartbeat(g_nor_total_io);
    if (media_status != NULL)
    {
        *media_status = UX_SLAVE_CLASS_STORAGE_SENSE_KEY_NO_SENSE;
    }
    return UX_SUCCESS;
}

static UINT msc_fl_media_write(VOID *storage, ULONG lun, UCHAR *data_pointer, ULONG number_blocks,
                               ULONG lba, ULONG *media_status)
{
    EXAMPLE_UNUSED(storage);
    EXAMPLE_UNUSED(lun);

    UINT status = g_flash_ops->write_sectors(lba, number_blocks, data_pointer);
    if (status != UX_SUCCESS)
    {
        if (media_status != NULL)
        {
            *media_status = UX_DEVICE_CLASS_STORAGE_SENSE_STATUS(
                UX_SLAVE_CLASS_STORAGE_SENSE_KEY_MEDIUM_ERROR, 0x0Cu, 0x00u);
        }
        return UX_ERROR;
    }

    g_nor_total_io += number_blocks;
    example_platform_heartbeat(g_nor_total_io);
    if (media_status != NULL)
    {
        *media_status = UX_SLAVE_CLASS_STORAGE_SENSE_KEY_NO_SENSE;
    }
    return UX_SUCCESS;
}

static UINT msc_fl_media_flush(VOID *storage, ULONG lun, ULONG number_blocks, ULONG lba,
                               ULONG *media_status)
{
    EXAMPLE_UNUSED(storage);
    EXAMPLE_UNUSED(lun);
    EXAMPLE_UNUSED(number_blocks);
    EXAMPLE_UNUSED(lba);

    UINT status = g_flash_ops->sync();
    if (media_status != NULL)
    {
        *media_status = UX_SLAVE_CLASS_STORAGE_SENSE_KEY_NO_SENSE;
    }
    return status;
}

static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_CHECK(g_flash_ops->init());
    flash_disk_format_fat12();

    static UX_SLAVE_CLASS_STORAGE_PARAMETER storage_param;
    memset(&storage_param, 0, sizeof(storage_param));
    storage_param.ux_slave_class_storage_instance_activate = msc_fl_activate;
    storage_param.ux_slave_class_storage_instance_deactivate = msc_fl_deactivate;
    storage_param.ux_slave_class_storage_parameter_number_lun = 1u;
    storage_param.ux_slave_class_storage_parameter_vendor_id = g_msc_vendor_id;
    storage_param.ux_slave_class_storage_parameter_product_id = g_msc_product_id;
    storage_param.ux_slave_class_storage_parameter_product_rev = g_msc_product_rev;
    storage_param.ux_slave_class_storage_parameter_product_serial = g_msc_product_serial;

    UX_SLAVE_CLASS_STORAGE_LUN *lun0 = &storage_param.ux_slave_class_storage_parameter_lun[0];
    lun0->ux_slave_class_storage_media_last_lba = g_flash_ops->sector_count - 1u;
    lun0->ux_slave_class_storage_media_block_length = g_flash_ops->sector_size;
    lun0->ux_slave_class_storage_media_type = UX_SLAVE_CLASS_STORAGE_MEDIA_FAT_DISK;
    lun0->ux_slave_class_storage_media_removable_flag = 0x80u;
    lun0->ux_slave_class_storage_media_read_only_flag = UX_FALSE;
    lun0->ux_slave_class_storage_media_read = msc_fl_media_read;
    lun0->ux_slave_class_storage_media_write = msc_fl_media_write;
    lun0->ux_slave_class_storage_media_flush = msc_fl_media_flush;
    lun0->ux_slave_class_storage_media_status = msc_fl_media_status;

    ux_example_stack_cfg_t cfg = {
        .pool = g_ux_pool,
        .pool_size = sizeof(g_ux_pool),
#ifdef WCH_USBX_FS
        .hs_framework = UX_NULL,
        .hs_framework_len = 0u,
#else
        .hs_framework = g_hs_framework,
        .hs_framework_len = sizeof(g_hs_framework),
#endif
        .fs_framework = g_fs_framework,
        .fs_framework_len = sizeof(g_fs_framework),
        .string_framework = g_string_framework,
        .string_framework_len = sizeof(g_string_framework) - 1u,
        .language_framework = ux_example_lang_en_us,
        .language_framework_len = sizeof(ux_example_lang_en_us),
        .change_callback = ux_example_device_change_callback,
    };

    EXAMPLE_CHECK(ux_example_stack_start(&cfg));
    EXAMPLE_CHECK(ux_device_stack_class_register(_ux_system_slave_class_storage_name,
                                                 ux_device_class_storage_entry, 1u, 0u,
                                                 &storage_param));
    EXAMPLE_CHECK(ux_example_dcd_start(0u));
    EXAMPLE_LOG_INFO(TAG, "USBX MSC Flash Disk ready (erases=%lu)", g_nor_total_erases);

    for (;;)
    {
        tx_thread_sleep(example_ms_to_ticks(2000u));
        EXAMPLE_LOG_INFO(TAG, "active=%u io_sectors=%lu total_erases=%lu", g_msc_active,
                         g_nor_total_io, g_nor_total_erases);
    }
}

UINT example_init(void)
{
    return tx_thread_create(&g_worker_thread, "msc_fl", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), UX_EX_WORKER_PRIORITY, UX_EX_CTRL_PRIORITY,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
