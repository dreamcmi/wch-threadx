/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief USBX DFU 1.1 固件升级类示例：EP0 块下载、回读、状态通知与 CRC-32 计算。
 * @details 本示例仅使用控制端点 EP0（零数据端点），兼容全部 WCH USBFS 与 USBHS 控制器：
 *          - 默认以 DFU Mode（Protocol 0x02）枚举，支持主机 dfu-util 直接下发固件镜像（Download）
 *            与回读镜像（Upload）；
 *          - 将固件块写入 RAM，下载结束后报告接收长度和 IEEE CRC-32，供主机回读比对。
 */
#include "ux_example_common.h"
#include "ux_device_class_dfu.h"

#define TAG "UX_DFU"

enum
{
    DFU_TRANSFER_SIZE = 128u, /* 须 <= UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH (256 B) */
    DFU_REV = 0x0111u,        /* Windows 按设备版本缓存 OS 描述符，标准 DFU 版本仍为 1.1。 */
    DFU_MS_VENDOR_CODE = 0x20u,
    DFU_DETACH_TIMEOUT_MS = 1000u,
    DFU_CONFIG_TOTAL_LEN = 27u,
#ifdef WCH_USBX_H417
    DFU_SLOT_SIZE = 8192u,
    DFU_POOL_SIZE = 8192u,
#else
    DFU_SLOT_SIZE = 2048u, /* CH32V317 32 KiB SRAM 下的紧凑升级暂存区 */
    DFU_POOL_SIZE = 4096u,
#endif
};

_Static_assert(DFU_TRANSFER_SIZE <= UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH,
               "DFU wTransferSize must fit USBX control transfer buffer");

/* clang-format off */
/* 能力位：支持下载、上传与 Manifest 容忍；不设置 WILL_DETACH，避免依赖 DCD 软断开扩展。 */
#define DFU_CAPABILITIES                                                                           \
    (UX_SLAVE_CLASS_DFU_CAPABILITY_CAN_DOWNLOAD | UX_SLAVE_CLASS_DFU_CAPABILITY_CAN_UPLOAD |       \
     UX_SLAVE_CLASS_DFU_CAPABILITY_MANIFESTATION_TOLERANT)

#define DFU_CONFIG_DESC                                                                            \
    UX_EX_CONFIG_DESC(DFU_CONFIG_TOTAL_LEN, 1u, 1u, 0u, 0x80u, 50u),                               \
    UX_EX_INTERFACE_DESC(0u, 0u, 0u, UX_SLAVE_CLASS_DFU_CLASS, UX_SLAVE_CLASS_DFU_SUBCLASS,        \
                         UX_SLAVE_CLASS_DFU_PROTOCOL_DFU_MODE, 4u),                                \
    /* 9 字节 DFU 功能描述符 (0x21) */                                                              \
    9u, UX_DFU_FUNCTIONAL_DESCRIPTOR_ITEM, DFU_CAPABILITIES, UX_EX_LE16(DFU_DETACH_TIMEOUT_MS),    \
        UX_EX_LE16(DFU_TRANSFER_SIZE), UX_EX_LE16(0x0110u)

#ifdef WCH_USBX_FS
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE40u, DFU_REV, 1u, 2u, 3u, 1u),
    DFU_CONFIG_DESC,
};
_Static_assert(sizeof(g_fs_framework) == 18u + DFU_CONFIG_TOTAL_LEN, "FS DFU descriptor size");
#else
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE40u, DFU_REV, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0x00u, 0x00u, 0x00u, 1u),
    DFU_CONFIG_DESC,
};

static UCHAR g_hs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE40u, DFU_REV, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0x00u, 0x00u, 0x00u, 1u),
    DFU_CONFIG_DESC,
};
_Static_assert(sizeof(g_hs_framework) == 18u + 10u + DFU_CONFIG_TOTAL_LEN,
               "HS DFU descriptor size");
#endif

static UCHAR g_string_framework[] =
    "\x09\x04\x01\x03" "WCH"
    "\x09\x04\x02\x10" "WCH USBX DFU 1.1"
    "\x09\x04\x03\x0a" "WCHDFU0100"
#ifdef WCH_USBX_H417
    "\x09\x04\x04\x12" "@RAM Slot0 /8K/128"
#else
    "\x09\x04\x04\x12" "@RAM Slot0 /2K/128"
#endif
    "\x00\x00\xee\x08" "MSFT100\x20";
/* clang-format on */

/* Microsoft OS 1.0 兼容 ID 只绑定接口 0，不更改标准 DFU 描述符或增加数据端点。 */
static const UCHAR g_dfu_compat_id[40] = {
    40u, 0u, 0u, 0u, 0u, 1u, 4u, 0u, 1u, [16] = 0u, 1u, 'W', 'I', 'N', 'U', 'S', 'B'};

/* 使用 DFU 示例专用的接口 GUID，主机可与 WinUsbBulk 分开枚举。 */
static const struct
{
    UCHAR header[20];
    uint16_t property[20];
    UCHAR length[4];
    uint16_t guid[39];
} g_dfu_ext_props = {
    .header = {142u, 0u, 0u, 0u, 0u, 1u, 5u, 0u, 1u, 0u, 132u, 0u, 0u, 0u, 1u, 0u, 0u, 0u, 40u, 0u},
    .property = u"DeviceInterfaceGUID",
    .length = {78u, 0u, 0u, 0u},
    .guid = u"{209E1586-744C-42A3-9752-93CDDB7CB63D}",
};
_Static_assert(sizeof(g_dfu_ext_props) == 142u &&
                   sizeof(g_dfu_ext_props) <= UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH,
               "DFU Microsoft OS descriptor must fit EP0 control buffer");

/** @brief 仅响应 Microsoft OS 1.0 兼容 ID 和扩展属性的控制读请求，支持先读取描述符头。 */
static UINT dfu_ms_request(ULONG request, ULONG value, ULONG index, ULONG length, UCHAR *data,
                           ULONG *size)
{
    const UX_SLAVE_ENDPOINT *ep0 =
        &_ux_system_slave->ux_system_slave_device.ux_slave_device_control_endpoint;
    UCHAR type = ep0->ux_slave_endpoint_transfer_request.ux_slave_transfer_request_setup[0];
    if (request != DFU_MS_VENDOR_CODE || value != 0u || length == 0u)
    {
        return UX_INVALID_PARAMETER;
    }

    const void *desc;
    ULONG bytes;
    if (index == 4u && type == 0xC0u)
    {
        desc = g_dfu_compat_id;
        bytes = sizeof(g_dfu_compat_id);
    }
    else if (index == 5u && (type == 0xC0u || type == 0xC1u))
    {
        desc = &g_dfu_ext_props;
        bytes = sizeof(g_dfu_ext_props);
    }
    else
    {
        return UX_INVALID_PARAMETER;
    }
    if (bytes > length)
    {
        bytes = length;
    }
    if (bytes > *size)
    {
        return UX_MEMORY_INSUFFICIENT;
    }
    memcpy(data, desc, bytes);
    *size = bytes;
    return UX_SUCCESS;
}

typedef enum
{
    DFU_DOWNLOAD_IDLE = 0u,
    DFU_DOWNLOAD_RECEIVING,
    DFU_DOWNLOAD_RECEIVED,
    DFU_DOWNLOAD_FAILED
} dfu_download_state_t;

static UX_EX_POOL_ATTR UCHAR g_ux_pool[DFU_POOL_SIZE];
static _Alignas(4) UCHAR g_fw_slot[DFU_SLOT_SIZE];

static UX_SLAVE_CLASS_DFU *volatile g_dfu;
static volatile ULONG g_image_len;
static volatile ULONG g_image_crc32;
static volatile ULONG g_blocks_written;
static volatile ULONG g_blocks_read;
static volatile dfu_download_state_t g_download_state = DFU_DOWNLOAD_IDLE;

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[UX_EX_STACK_SMALL];

/** @brief 计算标准 IEEE 802.3 CRC-32（无查表，节省 Flash，适合校验小容量镜像）。 */
static ULONG calc_crc32(const UCHAR *data, ULONG len)
{
    ULONG crc = 0xFFFFFFFFu;
    for (ULONG i = 0u; i < len; ++i)
    {
        crc ^= (ULONG)data[i];
        for (UINT bit = 0u; bit < 8u; ++bit)
        {
            if ((crc & 1u) != 0u)
            {
                crc = (crc >> 1) ^ 0xEDB88320u;
            }
            else
            {
                crc >>= 1;
            }
        }
    }
    return ~crc;
}

static void dfu_activate(VOID *instance)
{
    g_dfu = (UX_SLAVE_CLASS_DFU *)instance;
    ux_example_state_notify(UX_DEVICE_CONFIGURED);
    EXAMPLE_LOG_INFO(TAG, "DFU 1.1 activated (slot=%u B, transfer=%u B)", DFU_SLOT_SIZE,
                     DFU_TRANSFER_SIZE);
}

static void dfu_deactivate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    g_dfu = UX_NULL;
    EXAMPLE_LOG_INFO(TAG, "DFU 1.1 deactivated");
}

/** @brief DFU_UPLOAD 回调：按块号向主机回传暂存区中的固件数据；到达末尾返回 0 字节结束。 */
static UINT dfu_read(VOID *dfu, ULONG block_number, UCHAR *data_pointer, ULONG length,
                     ULONG *actual_length)
{
    EXAMPLE_UNUSED(dfu);
    ULONG offset = block_number * DFU_TRANSFER_SIZE;
    ULONG total = g_image_len;

    if (offset >= total)
    {
        *actual_length = 0u;
        return UX_SUCCESS;
    }

    ULONG remain = total - offset;
    ULONG copy_len = length < remain ? length : remain;
    memcpy(data_pointer, &g_fw_slot[offset], copy_len);
    *actual_length = copy_len;
    ++g_blocks_read;
    example_platform_heartbeat(g_blocks_written + g_blocks_read);
    return UX_SUCCESS;
}

/** @brief DFU_DNLOAD 回调：按块顺序写入 RAM，向 USBX 返回本次实际写入长度。 */
static UINT dfu_write(VOID *dfu, ULONG block_number, UCHAR *data_pointer, ULONG length,
                      ULONG *actual_length)
{
    EXAMPLE_UNUSED(dfu);
    *actual_length = 0u;
    /* 只有末块允许短写，避免漏块时把暂存区填充值当成下载内容。 */
    ULONG offset = g_image_len;
    if (g_download_state != DFU_DOWNLOAD_RECEIVING ||
        block_number >= DFU_SLOT_SIZE / DFU_TRANSFER_SIZE ||
        block_number * DFU_TRANSFER_SIZE != offset || length == 0u || length > DFU_TRANSFER_SIZE ||
        length > DFU_SLOT_SIZE - offset)
    {
        g_download_state = DFU_DOWNLOAD_FAILED;
        g_image_len = 0u;
        EXAMPLE_LOG_ERR(TAG, "DFU write rejected: block=%lu len=%lu offset=%lu", block_number,
                        length, offset);
        return UX_ERROR;
    }

    memcpy(&g_fw_slot[offset], data_pointer, length);
    *actual_length = length;
    g_image_len = offset + length;
    ++g_blocks_written;
    example_platform_heartbeat(g_blocks_written + g_blocks_read);
    return UX_SUCCESS;
}

/** @brief DFU_GETSTATUS 媒体状态回调：向 USBX 汇报 RAM 写入状态。 */
static UINT dfu_get_status(VOID *dfu, ULONG *media_status)
{
    EXAMPLE_UNUSED(dfu);
    if (media_status != NULL)
    {
        *media_status = (g_download_state == DFU_DOWNLOAD_FAILED)
                            ? UX_SLAVE_CLASS_DFU_MEDIA_STATUS_ERROR
                            : UX_SLAVE_CLASS_DFU_MEDIA_STATUS_OK;
    }
    return UX_SUCCESS;
}

/** @brief 下载开始时初始化暂存区，结束时只计算 CRC-32，原始文件由主机持有。 */
static UINT dfu_notify(VOID *dfu, ULONG notification)
{
    EXAMPLE_UNUSED(dfu);
    switch (notification)
    {
    case UX_SLAVE_CLASS_DFU_NOTIFICATION_BEGIN_DOWNLOAD:
        memset(g_fw_slot, 0xFF, sizeof(g_fw_slot));
        g_image_len = 0u;
        g_image_crc32 = 0u;
        g_download_state = DFU_DOWNLOAD_RECEIVING;
        EXAMPLE_LOG_INFO(TAG, "DFU download begin");
        break;

    case UX_SLAVE_CLASS_DFU_NOTIFICATION_END_DOWNLOAD:
        if (g_download_state == DFU_DOWNLOAD_RECEIVING && g_image_len > 0u)
        {
            g_image_crc32 = calc_crc32(g_fw_slot, g_image_len);
            g_download_state = DFU_DOWNLOAD_RECEIVED;
            EXAMPLE_LOG_INFO(TAG, "DFU received %lu bytes, CRC32=0x%08lx", g_image_len,
                             g_image_crc32);
        }
        else
        {
            g_download_state = DFU_DOWNLOAD_FAILED;
            EXAMPLE_LOG_WARN(TAG, "DFU download incomplete");
        }
        break;

    case UX_SLAVE_CLASS_DFU_NOTIFICATION_ABORT_DOWNLOAD:
        if (g_download_state == DFU_DOWNLOAD_RECEIVING)
        {
            g_download_state = DFU_DOWNLOAD_IDLE;
            g_image_len = 0u;
            EXAMPLE_LOG_WARN(TAG, "DFU download aborted");
        }
        break;

    case UX_SLAVE_CLASS_DFU_NOTIFICATION_BEGIN_UPLOAD:
        EXAMPLE_LOG_INFO(TAG, "DFU upload begin (%lu bytes available)", g_image_len);
        break;

    case UX_SLAVE_CLASS_DFU_NOTIFICATION_END_UPLOAD:
        EXAMPLE_LOG_INFO(TAG, "DFU upload complete");
        break;

    case UX_SLAVE_CLASS_DFU_NOTIFICATION_ABORT_UPLOAD:
        EXAMPLE_LOG_WARN(TAG, "DFU upload aborted");
        break;

    default:
        break;
    }
    return UX_SUCCESS;
}

/** @brief 让已接收完毕的 RAM 镜像按 ManifestationTolerant 约定直接进入 dfuIDLE。 */
static UINT dfu_ram_entry(UX_SLAVE_CLASS_COMMAND *command)
{
    /* USBX 6.5.2 在 MANIFEST_SYNC 的 GETSTATUS 成功路径固定进入 WAIT_RESET。
       本例没有待写入的 Flash，END_DOWNLOAD 已完成全部 RAM 操作。仅对接口 0 的
       标准 GETSTATUS 转入空闲状态，仍由上游生成状态响应，错误状态保持不变。 */
    if (command->ux_slave_class_command_request == UX_SLAVE_CLASS_COMMAND_REQUEST &&
        g_download_state == DFU_DOWNLOAD_RECEIVED &&
        _ux_system_slave->ux_system_slave_device_dfu_state_machine ==
            UX_SYSTEM_DFU_STATE_DFU_MANIFEST_SYNC)
    {
        static const UCHAR get_status[UX_SETUP_SIZE] = {UX_DEVICE_CLASS_DFU_REQTYPE_INTERFACE_GET,
                                                        UX_SLAVE_CLASS_DFU_COMMAND_GET_STATUS,
                                                        0u,
                                                        0u,
                                                        0u,
                                                        0u,
                                                        UX_SLAVE_CLASS_DFU_GET_STATUS_LENGTH,
                                                        0u};
        const UX_SLAVE_ENDPOINT *ep0 =
            &_ux_system_slave->ux_system_slave_device.ux_slave_device_control_endpoint;
        if (memcmp(ep0->ux_slave_endpoint_transfer_request.ux_slave_transfer_request_setup,
                   get_status, sizeof(get_status)) == 0)
        {
            _ux_system_slave->ux_system_slave_device_dfu_state_machine =
                UX_SYSTEM_DFU_STATE_DFU_IDLE;
        }
    }
    return ux_device_class_dfu_entry(command);
}

static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    /* 预置一小段初始演示镜像，未下载前也可直接通过 dfu-util -U 回读验证。 */
    static const char k_initial_fw[] = "WCH-THREADX-USBX-DFU-DEMO-V1.0\n";
    memset(g_fw_slot, 0xFF, sizeof(g_fw_slot));
    g_image_len = (ULONG)(sizeof(k_initial_fw) - 1u);
    memcpy(g_fw_slot, k_initial_fw, g_image_len);
    g_image_crc32 = calc_crc32(g_fw_slot, g_image_len);

    static UX_SLAVE_CLASS_DFU_PARAMETER dfu_param = {
        .ux_slave_class_dfu_parameter_will_detach = UX_FALSE,
        .ux_slave_class_dfu_parameter_capabilities = DFU_CAPABILITIES,
        .ux_slave_class_dfu_parameter_instance_activate = dfu_activate,
        .ux_slave_class_dfu_parameter_instance_deactivate = dfu_deactivate,
        .ux_slave_class_dfu_parameter_read = dfu_read,
        .ux_slave_class_dfu_parameter_write = dfu_write,
        .ux_slave_class_dfu_parameter_get_status = dfu_get_status,
        .ux_slave_class_dfu_parameter_notify = dfu_notify,
        .ux_slave_class_dfu_parameter_framework = g_fs_framework,
        .ux_slave_class_dfu_parameter_framework_length = sizeof(g_fs_framework),
    };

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
    EXAMPLE_CHECK(ux_device_stack_microsoft_extension_register(DFU_MS_VENDOR_CODE, dfu_ms_request));
    EXAMPLE_CHECK(ux_device_stack_class_register(_ux_system_slave_class_dfu_name, dfu_ram_entry, 1u,
                                                 0u, &dfu_param));
    EXAMPLE_CHECK(ux_example_dcd_start(0u));
    EXAMPLE_LOG_INFO(TAG, "USBX DFU 1.1 ready (initial CRC32=0x%08lx)", g_image_crc32);

    UCHAR prev_state = 0xFFu;
    for (;;)
    {
        tx_thread_sleep(example_ms_to_ticks(500u));
        UX_SLAVE_CLASS_DFU *dfu = g_dfu;
        if (dfu != UX_NULL)
        {
            UCHAR cur_state = ux_device_class_dfu_state_get(dfu);
            if (cur_state != prev_state)
            {
                prev_state = cur_state;
                EXAMPLE_LOG_INFO(TAG, "DFU state=%u download=%u len=%lu crc=0x%08lx",
                                 (UINT)cur_state, (UINT)g_download_state, g_image_len,
                                 g_image_crc32);
            }
        }
    }
}

UINT example_init(void)
{
    return tx_thread_create(&g_worker_thread, "ux_dfu", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), UX_EX_WORKER_PRIORITY, UX_EX_CTRL_PRIORITY,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
