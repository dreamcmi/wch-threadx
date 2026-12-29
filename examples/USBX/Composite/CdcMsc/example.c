/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief USBX 复合设备示例：CDC ACM 虚拟串口 + MSC RAM Disk（IAD 多接口多类并行服务）。
 * @details 配置包含 3 个接口与 5 个端点：
 *          - IAD 绑定接口 0/1 到 CDC ACM（EP1 OUT / EP2 IN / EP3 Notify IN）；
 *          - 接口 2 注册 MSC Storage（EP4 OUT / EP5 IN），内置预格式化 FAT12 RAM 磁盘；
 *          - CH32V317 为满足 32 KiB SRAM 约束，RAM 磁盘采用紧凑 4 KiB（8 扇区），
 *            CH32H417 采用 16 KiB（32 扇区）。
 */
#include "ux_example_common.h"
#include "ux_device_class_cdc_acm.h"
#include "ux_device_class_storage.h"

#define TAG "UX_CDC_MSC"

enum
{
    CM_CDC_EP_OUT = 0x01u,
    CM_CDC_EP_IN = 0x82u,
    CM_CDC_EP_NOTIFY = 0x83u,
    CM_MSC_EP_OUT = 0x04u,
    CM_MSC_EP_IN = 0x85u,
    CM_CONFIG_TOTAL_LEN = 98u,
    CM_SECTOR_SIZE = 512u,
    CM_BULK_FS_MPS = 64u,
    CM_BULK_HS_MPS = 512u,
#ifdef WCH_USBX_H417
    CM_SECTOR_COUNT = 32u, /* 16 KiB RAM Disk */
    CM_POOL_SIZE = 24576u,
#else
    CM_SECTOR_COUNT = 8u, /* 4 KiB RAM Disk，确保 V317 32 KiB SRAM 充裕链接 */
    CM_POOL_SIZE = 16384u,
#endif
};

/* clang-format off */
#define COMP_CDC_MSC_CONFIG_DESC(bulk_mps, cdc_int)                                                \
    UX_EX_CONFIG_DESC(CM_CONFIG_TOTAL_LEN, 3u, 1u, 0u, 0x80u, 50u),                                \
    /* 功能 1：CDC ACM（IAD 覆盖接口 0 与接口 1） */                                                 \
    UX_EX_IAD_DESC(0u, 2u, 0x02u, 0x02u, 0x01u, 0u),                                               \
    UX_EX_INTERFACE_DESC(0u, 0u, 1u, 0x02u, 0x02u, 0x01u, 0u),                                     \
    UX_EX_CDC_FUNC_DESCS(0u, 1u),                                                                  \
    UX_EX_ENDPOINT_DESC(CM_CDC_EP_NOTIFY, UX_INTERRUPT_ENDPOINT, 16u, (cdc_int)),                  \
    UX_EX_INTERFACE_DESC(1u, 0u, 2u, 0x0Au, 0x00u, 0x00u, 0u),                                     \
    UX_EX_ENDPOINT_DESC(CM_CDC_EP_OUT, UX_BULK_ENDPOINT, (bulk_mps), 0u),                          \
    UX_EX_ENDPOINT_DESC(CM_CDC_EP_IN, UX_BULK_ENDPOINT, (bulk_mps), 0u),                           \
    /* 功能 2：MSC Mass Storage（接口 2） */                                                        \
    UX_EX_INTERFACE_DESC(2u, 0u, 2u, UX_SLAVE_CLASS_STORAGE_CLASS,                                 \
                         UX_SLAVE_CLASS_STORAGE_SUBCLASS_SCSI,                                     \
                         UX_SLAVE_CLASS_STORAGE_PROTOCOL_BO, 0u),                                  \
    UX_EX_ENDPOINT_DESC(CM_MSC_EP_OUT, UX_BULK_ENDPOINT, (bulk_mps), 0u),                          \
    UX_EX_ENDPOINT_DESC(CM_MSC_EP_IN, UX_BULK_ENDPOINT, (bulk_mps), 0u)

#ifdef WCH_USBX_FS
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0xEFu, 0x02u, 0x01u, UX_EX_VID_WCH, 0xFE61u, 0x0100u, 1u, 2u, 3u, 1u),
    COMP_CDC_MSC_CONFIG_DESC(CM_BULK_FS_MPS, 16u),
};
_Static_assert(sizeof(g_fs_framework) == 18u + CM_CONFIG_TOTAL_LEN, "FS CDC+MSC size");
#else
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0xEFu, 0x02u, 0x01u, UX_EX_VID_WCH, 0xFE61u, 0x0100u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0xEFu, 0x02u, 0x01u, 1u),
    COMP_CDC_MSC_CONFIG_DESC(CM_BULK_FS_MPS, 16u),
};

static UCHAR g_hs_framework[] = {
    UX_EX_DEVICE_DESC(0xEFu, 0x02u, 0x01u, UX_EX_VID_WCH, 0xFE61u, 0x0100u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0xEFu, 0x02u, 0x01u, 1u),
    COMP_CDC_MSC_CONFIG_DESC(CM_BULK_HS_MPS, 8u),
};
_Static_assert(sizeof(g_hs_framework) == 18u + 10u + CM_CONFIG_TOTAL_LEN, "HS CDC+MSC size");
#endif

static UCHAR g_string_framework[] =
    "\x09\x04\x01\x03" "WCH"
    "\x09\x04\x02\x10" "WCH USBX CDC+MSC"
    "\x09\x04\x03\x0c" "WCHCM0000100";
/* clang-format on */

static UCHAR g_vendor_id[] = "WCH     ";
static UCHAR g_product_id[] = "USBX CDC+MSC    ";
static UCHAR g_product_rev[] = "0100";
static UCHAR g_product_serial[] = "WCH-USBX-CDCMSC-0001";

static UX_EX_POOL_ATTR UCHAR g_ux_pool[CM_POOL_SIZE];
static _Alignas(4) UCHAR g_ram_disk[CM_SECTOR_COUNT * CM_SECTOR_SIZE];
static _Alignas(4) UCHAR g_cdc_buf[CM_BULK_HS_MPS];

static UX_SLAVE_CLASS_CDC_ACM *volatile g_cdc;
static volatile ULONG g_cdc_bytes;
static volatile ULONG g_msc_io_sectors;

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[UX_EX_STACK_SMALL];

static void format_fat12_disk(void)
{
    static const char k_readme[] = "WCH ThreadX USBX Composite CDC+MSC Demo\r\n";
    ULONG len = (ULONG)(sizeof(k_readme) - 1u);

    memset(g_ram_disk, 0, sizeof(g_ram_disk));

    UCHAR *bpb = &g_ram_disk[0];
    bpb[0] = 0xEBu;
    bpb[1] = 0x3Cu;
    bpb[2] = 0x90u;
    memcpy(&bpb[3], "MSDOS5.0", 8u);
    bpb[11] = (UCHAR)(CM_SECTOR_SIZE & 0xFFu);
    bpb[12] = (UCHAR)((CM_SECTOR_SIZE >> 8) & 0xFFu);
    bpb[13] = 1u;
    bpb[14] = 1u;
    bpb[16] = 1u;
    bpb[17] = 16u;
    bpb[19] = (UCHAR)(CM_SECTOR_COUNT & 0xFFu);
    bpb[20] = (UCHAR)((CM_SECTOR_COUNT >> 8) & 0xFFu);
    bpb[21] = 0xF8u;
    bpb[22] = 1u;
    bpb[24] = 1u;
    bpb[26] = 1u;
    bpb[38] = 0x29u;
    memcpy(&bpb[43], "WCH CDCMSC ", 11u);
    memcpy(&bpb[54], "FAT12   ", 8u);
    bpb[510] = 0x55u;
    bpb[511] = 0xAAu;

    UCHAR *fat = &g_ram_disk[1u * CM_SECTOR_SIZE];
    fat[0] = 0xF8u;
    fat[1] = 0xFFu;
    fat[2] = 0xFFu;
    fat[3] = 0xFFu;
    fat[4] = 0x0Fu;

    UCHAR *root = &g_ram_disk[2u * CM_SECTOR_SIZE];
    memcpy(&root[0], "WCH CDCMSC ", 11u);
    root[11] = 0x08u;
    memcpy(&root[32], "README  TXT", 11u);
    root[32 + 11] = 0x20u;
    root[32 + 26] = 2u;
    root[32 + 28] = (UCHAR)(len & 0xFFu);
    root[32 + 29] = (UCHAR)((len >> 8) & 0xFFu);

    memcpy(&g_ram_disk[3u * CM_SECTOR_SIZE], k_readme, len);
}

static void cm_cdc_activate(VOID *instance)
{
    UX_SLAVE_CLASS_CDC_ACM *cdc = (UX_SLAVE_CLASS_CDC_ACM *)instance;
    EXAMPLE_CHECK(ux_device_class_cdc_acm_ioctl(cdc, UX_SLAVE_CLASS_CDC_ACM_IOCTL_SET_READ_TIMEOUT,
                                                (VOID *)(uintptr_t)UX_EX_READ_TIMEOUT));
    g_cdc = cdc;
    ux_example_state_notify(UX_DEVICE_CONFIGURED);
    EXAMPLE_LOG_INFO(TAG, "Composite CDC activated");
}

static void cm_cdc_deactivate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    g_cdc = UX_NULL;
    EXAMPLE_LOG_INFO(TAG, "Composite CDC deactivated");
}

static void cm_msc_activate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    EXAMPLE_LOG_INFO(TAG, "Composite MSC activated (%u sectors)", CM_SECTOR_COUNT);
}

static void cm_msc_deactivate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    EXAMPLE_LOG_INFO(TAG, "Composite MSC deactivated");
}

static UINT cm_msc_status(VOID *storage, ULONG lun, ULONG media_id, ULONG *media_status)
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

static UINT cm_msc_read(VOID *storage, ULONG lun, UCHAR *data_pointer, ULONG number_blocks,
                        ULONG lba, ULONG *media_status)
{
    EXAMPLE_UNUSED(storage);
    EXAMPLE_UNUSED(lun);
    if (lba >= CM_SECTOR_COUNT || number_blocks > (CM_SECTOR_COUNT - lba))
    {
        if (media_status != NULL)
        {
            *media_status = UX_DEVICE_CLASS_STORAGE_SENSE_STATUS(
                UX_SLAVE_CLASS_STORAGE_SENSE_KEY_ILLEGAL_REQUEST, 0x21u, 0x00u);
        }
        return UX_ERROR;
    }
    memcpy(data_pointer, &g_ram_disk[lba * CM_SECTOR_SIZE], number_blocks * CM_SECTOR_SIZE);
    g_msc_io_sectors += number_blocks;
    example_platform_heartbeat(g_cdc_bytes + g_msc_io_sectors);
    if (media_status != NULL)
    {
        *media_status = UX_SLAVE_CLASS_STORAGE_SENSE_KEY_NO_SENSE;
    }
    return UX_SUCCESS;
}

static UINT cm_msc_write(VOID *storage, ULONG lun, UCHAR *data_pointer, ULONG number_blocks,
                         ULONG lba, ULONG *media_status)
{
    EXAMPLE_UNUSED(storage);
    EXAMPLE_UNUSED(lun);
    if (lba >= CM_SECTOR_COUNT || number_blocks > (CM_SECTOR_COUNT - lba))
    {
        if (media_status != NULL)
        {
            *media_status = UX_DEVICE_CLASS_STORAGE_SENSE_STATUS(
                UX_SLAVE_CLASS_STORAGE_SENSE_KEY_ILLEGAL_REQUEST, 0x21u, 0x00u);
        }
        return UX_ERROR;
    }
    memcpy(&g_ram_disk[lba * CM_SECTOR_SIZE], data_pointer, number_blocks * CM_SECTOR_SIZE);
    g_msc_io_sectors += number_blocks;
    example_platform_heartbeat(g_cdc_bytes + g_msc_io_sectors);
    if (media_status != NULL)
    {
        *media_status = UX_SLAVE_CLASS_STORAGE_SENSE_KEY_NO_SENSE;
    }
    return UX_SUCCESS;
}

static UINT cm_msc_flush(VOID *storage, ULONG lun, ULONG number_blocks, ULONG lba,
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

    format_fat12_disk();

    static UX_SLAVE_CLASS_CDC_ACM_PARAMETER cdc_param = {
        .ux_slave_class_cdc_acm_instance_activate = cm_cdc_activate,
        .ux_slave_class_cdc_acm_instance_deactivate = cm_cdc_deactivate,
        .ux_slave_class_cdc_acm_parameter_change = UX_NULL,
    };

    static UX_SLAVE_CLASS_STORAGE_PARAMETER storage_param;
    memset(&storage_param, 0, sizeof(storage_param));
    storage_param.ux_slave_class_storage_instance_activate = cm_msc_activate;
    storage_param.ux_slave_class_storage_instance_deactivate = cm_msc_deactivate;
    storage_param.ux_slave_class_storage_parameter_number_lun = 1u;
    storage_param.ux_slave_class_storage_parameter_vendor_id = g_vendor_id;
    storage_param.ux_slave_class_storage_parameter_product_id = g_product_id;
    storage_param.ux_slave_class_storage_parameter_product_rev = g_product_rev;
    storage_param.ux_slave_class_storage_parameter_product_serial = g_product_serial;

    UX_SLAVE_CLASS_STORAGE_LUN *lun0 = &storage_param.ux_slave_class_storage_parameter_lun[0];
    lun0->ux_slave_class_storage_media_last_lba = CM_SECTOR_COUNT - 1u;
    lun0->ux_slave_class_storage_media_block_length = CM_SECTOR_SIZE;
    lun0->ux_slave_class_storage_media_type = UX_SLAVE_CLASS_STORAGE_MEDIA_FAT_DISK;
    lun0->ux_slave_class_storage_media_removable_flag = 0x80u;
    lun0->ux_slave_class_storage_media_read_only_flag = UX_FALSE;
    lun0->ux_slave_class_storage_media_read = cm_msc_read;
    lun0->ux_slave_class_storage_media_write = cm_msc_write;
    lun0->ux_slave_class_storage_media_flush = cm_msc_flush;
    lun0->ux_slave_class_storage_media_status = cm_msc_status;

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
    EXAMPLE_CHECK(ux_device_stack_class_register(
        _ux_system_slave_class_cdc_acm_name, ux_device_class_cdc_acm_entry, 1u, 0u, &cdc_param));
    EXAMPLE_CHECK(ux_device_stack_class_register(_ux_system_slave_class_storage_name,
                                                 ux_device_class_storage_entry, 1u, 2u,
                                                 &storage_param));
    EXAMPLE_CHECK(ux_example_dcd_start(40u));
    EXAMPLE_LOG_INFO(TAG, "USBX Composite CDC+MSC ready");

    for (;;)
    {
        UX_SLAVE_CLASS_CDC_ACM *cdc = g_cdc;
        if (cdc == UX_NULL)
        {
            tx_thread_sleep(example_ms_to_ticks(50u));
            continue;
        }

        /* 一次只读一个协商包长，主机发满包后无需再发短包即可收到回显。 */
        ULONG packet_size = (_ux_system_slave->ux_system_slave_speed == UX_HIGH_SPEED_DEVICE)
                                ? CM_BULK_HS_MPS
                                : CM_BULK_FS_MPS;
        ULONG actual = 0u;
        UINT status = ux_device_class_cdc_acm_read(cdc, g_cdc_buf, packet_size, &actual);
        if ((status == UX_SUCCESS || status == UX_TRANSFER_TIMEOUT) && actual > 0u)
        {
            ULONG sent = 0u;
            if (ux_device_class_cdc_acm_write(cdc, g_cdc_buf, actual, &sent) == UX_SUCCESS)
            {
                g_cdc_bytes += sent;
                example_platform_heartbeat(g_cdc_bytes + g_msc_io_sectors);
            }
        }
        else if (status != UX_TRANSFER_TIMEOUT)
        {
            tx_thread_sleep(example_ms_to_ticks(10u));
        }
    }
}

UINT example_init(void)
{
    return tx_thread_create(&g_worker_thread, "comp_cm", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), UX_EX_RX_PRIORITY, UX_EX_CTRL_PRIORITY,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
