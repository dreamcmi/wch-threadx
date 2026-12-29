/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief USBX MSC Mass Storage RAM Disk 示例：内置预格式化 FAT12 内存盘与 SCSI 读写回调。
 * @details 上电时在静态 RAM 磁盘内构建标准 FAT12 引导扇区、FAT 表、根目录与 README.TXT，
 *          主机枚举后即可免格式化挂载读写。CH32V317 采用 8 KiB（16 扇区）适配 32 KiB SRAM，
 *          CH32H417 采用 32 KiB（64 扇区）。
 */
#include "ux_example_common.h"
#include "ux_device_class_storage.h"

#define TAG "UX_MSC_RAM"

enum
{
    MSC_EP_OUT = 0x01u,
    MSC_EP_IN = 0x82u,
    MSC_CONFIG_TOTAL_LEN = 32u,
    MSC_SECTOR_SIZE = 512u,
#ifdef WCH_USBX_H417
    MSC_SECTOR_COUNT = 64u, /* 32 KiB RAM Disk */
    MSC_POOL_SIZE = 16384u,
#else
    MSC_SECTOR_COUNT = 16u, /* 8 KiB RAM Disk，适配 V317 32 KiB SRAM */
    MSC_POOL_SIZE = 8192u,
#endif
};

/* clang-format off */
#define MSC_CONFIG_DESC(bulk_mps)                                                                  \
    UX_EX_CONFIG_DESC(MSC_CONFIG_TOTAL_LEN, 1u, 1u, 0u, 0x80u, 50u),                               \
    UX_EX_INTERFACE_DESC(0u, 0u, 2u, UX_SLAVE_CLASS_STORAGE_CLASS,                                 \
                         UX_SLAVE_CLASS_STORAGE_SUBCLASS_SCSI,                                     \
                         UX_SLAVE_CLASS_STORAGE_PROTOCOL_BO, 0u),                                  \
    UX_EX_ENDPOINT_DESC(MSC_EP_OUT, UX_BULK_ENDPOINT, (bulk_mps), 0u),                             \
    UX_EX_ENDPOINT_DESC(MSC_EP_IN, UX_BULK_ENDPOINT, (bulk_mps), 0u)

#ifdef WCH_USBX_FS
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE20u, 0x0100u, 1u, 2u, 3u, 1u),
    MSC_CONFIG_DESC(64u),
};
#else
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE20u, 0x0100u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0x00u, 0x00u, 0x00u, 1u),
    MSC_CONFIG_DESC(64u),
};

static UCHAR g_hs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE20u, 0x0100u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0x00u, 0x00u, 0x00u, 1u),
    MSC_CONFIG_DESC(512u),
};
#endif

static UCHAR g_string_framework[] =
    "\x09\x04\x01\x03" "WCH"
    "\x09\x04\x02\x15" "WCH USBX MSC RAM Disk"
    "\x09\x04\x03\x0c" "WCHMSC000100";
/* clang-format on */

/* USBX MSC Inquiry 固定长度字符串：Vendor 8 B、Product 16 B、Rev 4 B、Serial 20 B。 */
static UCHAR g_msc_vendor_id[] = "WCH     ";
static UCHAR g_msc_product_id[] = "USBX RAM Disk   ";
static UCHAR g_msc_product_rev[] = "0100";
static UCHAR g_msc_product_serial[] = "WCH-USBX-RAMDISK-001";

static UX_EX_POOL_ATTR UCHAR g_ux_pool[MSC_POOL_SIZE];
static _Alignas(4) UCHAR g_ram_disk[MSC_SECTOR_COUNT * MSC_SECTOR_SIZE];

static volatile UINT g_msc_active;
static volatile ULONG g_read_sectors_total;
static volatile ULONG g_write_sectors_total;

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[UX_EX_STACK_SMALL];

/** @brief 在内存盘 LBA 0..3 初始化一个最小标准 FAT12 文件系统（含 README.TXT）。 */
static void msc_format_fat12_ramdisk(void)
{
    static const char k_readme[] = "WCH ThreadX USBX MSC RAM Disk Demo\r\n"
                                   "Sector size: 512 bytes, FAT12 volume.\r\n";
    ULONG file_len = (ULONG)(sizeof(k_readme) - 1u);

    memset(g_ram_disk, 0, sizeof(g_ram_disk));

    /* LBA 0: FAT12 Boot Sector (BPB) */
    UCHAR *bpb = &g_ram_disk[0u * MSC_SECTOR_SIZE];
    bpb[0] = 0xEBu;
    bpb[1] = 0x3Cu;
    bpb[2] = 0x90u;
    memcpy(&bpb[3], "MSDOS5.0", 8u);
    bpb[11] = (UCHAR)(MSC_SECTOR_SIZE & 0xFFu);
    bpb[12] = (UCHAR)((MSC_SECTOR_SIZE >> 8) & 0xFFu);
    bpb[13] = 1u; /* Sectors per cluster */
    bpb[14] = 1u; /* Reserved sectors = 1 */
    bpb[15] = 0u;
    bpb[16] = 1u;  /* Number of FATs = 1 */
    bpb[17] = 16u; /* Root entries = 16 (1 sector) */
    bpb[18] = 0u;
    bpb[19] = (UCHAR)(MSC_SECTOR_COUNT & 0xFFu);
    bpb[20] = (UCHAR)((MSC_SECTOR_COUNT >> 8) & 0xFFu);
    bpb[21] = 0xF8u; /* Media descriptor */
    bpb[22] = 1u;    /* Sectors per FAT = 1 */
    bpb[23] = 0u;
    bpb[24] = 1u;    /* Sectors per track */
    bpb[26] = 1u;    /* Heads */
    bpb[38] = 0x29u; /* Extended boot signature */
    bpb[39] = 0x17u;
    bpb[40] = 0x04u;
    bpb[41] = 0x26u;
    bpb[42] = 0x20u;
    memcpy(&bpb[43], "WCH RAMDISK", 11u);
    memcpy(&bpb[54], "FAT12   ", 8u);
    bpb[510] = 0x55u;
    bpb[511] = 0xAAu;

    /* LBA 1: FAT12 表（Cluster 0/1 保留，Cluster 2 = EOF 0xFFF 分配给 README.TXT） */
    UCHAR *fat = &g_ram_disk[1u * MSC_SECTOR_SIZE];
    fat[0] = 0xF8u;
    fat[1] = 0xFFu;
    fat[2] = 0xFFu;
    fat[3] = 0xFFu;
    fat[4] = 0x0Fu;

    /* LBA 2: 根目录（条目 0 = 卷标，条目 1 = README.TXT） */
    UCHAR *root = &g_ram_disk[2u * MSC_SECTOR_SIZE];
    memcpy(&root[0], "WCH RAMDISK", 11u);
    root[11] = 0x08u; /* Volume Label */

    UCHAR *ent = &root[32];
    memcpy(&ent[0], "README  TXT", 11u);
    ent[11] = 0x20u; /* Archive */
    ent[26] = 2u;    /* First cluster low = 2 (LBA 3) */
    ent[27] = 0u;
    ent[28] = (UCHAR)(file_len & 0xFFu);
    ent[29] = (UCHAR)((file_len >> 8) & 0xFFu);
    ent[30] = (UCHAR)((file_len >> 16) & 0xFFu);
    ent[31] = (UCHAR)((file_len >> 24) & 0xFFu);

    /* LBA 3: Cluster 2 数据区（README.TXT 正文） */
    memcpy(&g_ram_disk[3u * MSC_SECTOR_SIZE], k_readme, file_len);
}

static void msc_activate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    g_msc_active = 1u;
    ux_example_state_notify(UX_DEVICE_CONFIGURED);
    EXAMPLE_LOG_INFO(TAG, "MSC RAM Disk activated (%u sectors, %u KiB)", MSC_SECTOR_COUNT,
                     (MSC_SECTOR_COUNT * MSC_SECTOR_SIZE) / 1024u);
}

static void msc_deactivate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    g_msc_active = 0u;
    EXAMPLE_LOG_INFO(TAG, "MSC RAM Disk deactivated");
}

static UINT msc_media_status(VOID *storage, ULONG lun, ULONG media_id, ULONG *media_status)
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

static UINT msc_media_read(VOID *storage, ULONG lun, UCHAR *data_pointer, ULONG number_blocks,
                           ULONG lba, ULONG *media_status)
{
    EXAMPLE_UNUSED(storage);
    EXAMPLE_UNUSED(lun);

    if (lba >= MSC_SECTOR_COUNT || number_blocks > (MSC_SECTOR_COUNT - lba))
    {
        if (media_status != NULL)
        {
            *media_status = UX_DEVICE_CLASS_STORAGE_SENSE_STATUS(
                UX_SLAVE_CLASS_STORAGE_SENSE_KEY_ILLEGAL_REQUEST, 0x21u, 0x00u);
        }
        return UX_ERROR;
    }

    memcpy(data_pointer, &g_ram_disk[lba * MSC_SECTOR_SIZE], number_blocks * MSC_SECTOR_SIZE);
    g_read_sectors_total += number_blocks;
    example_platform_heartbeat(g_read_sectors_total + g_write_sectors_total);
    if (media_status != NULL)
    {
        *media_status = UX_SLAVE_CLASS_STORAGE_SENSE_KEY_NO_SENSE;
    }
    return UX_SUCCESS;
}

static UINT msc_media_write(VOID *storage, ULONG lun, UCHAR *data_pointer, ULONG number_blocks,
                            ULONG lba, ULONG *media_status)
{
    EXAMPLE_UNUSED(storage);
    EXAMPLE_UNUSED(lun);

    if (lba >= MSC_SECTOR_COUNT || number_blocks > (MSC_SECTOR_COUNT - lba))
    {
        if (media_status != NULL)
        {
            *media_status = UX_DEVICE_CLASS_STORAGE_SENSE_STATUS(
                UX_SLAVE_CLASS_STORAGE_SENSE_KEY_ILLEGAL_REQUEST, 0x21u, 0x00u);
        }
        return UX_ERROR;
    }

    memcpy(&g_ram_disk[lba * MSC_SECTOR_SIZE], data_pointer, number_blocks * MSC_SECTOR_SIZE);
    g_write_sectors_total += number_blocks;
    example_platform_heartbeat(g_read_sectors_total + g_write_sectors_total);
    if (media_status != NULL)
    {
        *media_status = UX_SLAVE_CLASS_STORAGE_SENSE_KEY_NO_SENSE;
    }
    return UX_SUCCESS;
}

static UINT msc_media_flush(VOID *storage, ULONG lun, ULONG number_blocks, ULONG lba,
                            ULONG *media_status)
{
    EXAMPLE_UNUSED(storage);
    EXAMPLE_UNUSED(lun);
    EXAMPLE_UNUSED(number_blocks);
    EXAMPLE_UNUSED(lba);
    if (media_status != NULL)
    {
        *media_status = UX_SLAVE_CLASS_STORAGE_SENSE_KEY_NO_SENSE;
    }
    return UX_SUCCESS;
}

static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    msc_format_fat12_ramdisk();

    static UX_SLAVE_CLASS_STORAGE_PARAMETER storage_param;
    memset(&storage_param, 0, sizeof(storage_param));
    storage_param.ux_slave_class_storage_instance_activate = msc_activate;
    storage_param.ux_slave_class_storage_instance_deactivate = msc_deactivate;
    storage_param.ux_slave_class_storage_parameter_number_lun = 1u;
    storage_param.ux_slave_class_storage_parameter_vendor_id = g_msc_vendor_id;
    storage_param.ux_slave_class_storage_parameter_product_id = g_msc_product_id;
    storage_param.ux_slave_class_storage_parameter_product_rev = g_msc_product_rev;
    storage_param.ux_slave_class_storage_parameter_product_serial = g_msc_product_serial;

    UX_SLAVE_CLASS_STORAGE_LUN *lun0 = &storage_param.ux_slave_class_storage_parameter_lun[0];
    lun0->ux_slave_class_storage_media_last_lba = MSC_SECTOR_COUNT - 1u;
    lun0->ux_slave_class_storage_media_block_length = MSC_SECTOR_SIZE;
    lun0->ux_slave_class_storage_media_type = UX_SLAVE_CLASS_STORAGE_MEDIA_FAT_DISK;
    lun0->ux_slave_class_storage_media_removable_flag = 0x80u;
    lun0->ux_slave_class_storage_media_read_only_flag = UX_FALSE;
    lun0->ux_slave_class_storage_media_read = msc_media_read;
    lun0->ux_slave_class_storage_media_write = msc_media_write;
    lun0->ux_slave_class_storage_media_flush = msc_media_flush;
    lun0->ux_slave_class_storage_media_status = msc_media_status;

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
    EXAMPLE_LOG_INFO(TAG, "USBX MSC RAM Disk ready");

    for (;;)
    {
        tx_thread_sleep(example_ms_to_ticks(2000u));
        EXAMPLE_LOG_INFO(TAG, "active=%u read_sec=%lu write_sec=%lu", g_msc_active,
                         g_read_sectors_total, g_write_sectors_total);
    }
}

UINT example_init(void)
{
    return tx_thread_create(&g_worker_thread, "msc_ram", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), UX_EX_WORKER_PRIORITY, UX_EX_CTRL_PRIORITY,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
