/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief USBX WinUSB 自定义批量设备类示例：Microsoft OS 1.0 描述符 + 高速/全速并行回显。
 * @details 保留原仓实测能力：
 *          - 通过字符串描述符 0xEE（"MSFT100\x20"）与
 * ux_device_stack_microsoft_extension_register() 返回 Microsoft OS 1.0 WCID ("WINUSB") 与
 * DeviceInterfaceGUID，Windows 下免 INF 自动加载 WinUSB；
 *          - 自定义 Vendor-Specific（0xFF）设备类直接驱动 EP1 OUT / EP2 IN 零拷贝 DMA 收发；
 *          - 双线程（收/发）轮转 DMA 缓冲块，CH32H417 V5F HS 自动落入 .usb_dma 共享 SRAM。
 */
#include "ux_example_common.h"

#define TAG "UX_WINUSB"

enum
{
    WINUSB_EP_OUT = 0x01u,
    WINUSB_EP_IN = 0x82u,
    WINUSB_VENDOR_CODE = 0x20u,
    WINUSB_CONFIG_TOTAL_LEN = 32u,
#if defined(WCH_USBX_H417) && defined(WCH_USBX_HS)
    WINUSB_BLOCKS = 2u,
    WINUSB_BLOCK_SIZE = 8192u,
    WINUSB_POOL_SIZE = 16384u,
#elif defined(WCH_USBX_H417)
    WINUSB_BLOCKS = 4u,
    WINUSB_BLOCK_SIZE = 1024u,
    WINUSB_POOL_SIZE = 8192u,
#elif defined(WCH_USBX_FS)
    WINUSB_BLOCKS = 3u,
    WINUSB_BLOCK_SIZE = 1024u,
    WINUSB_POOL_SIZE = 2560u,
#else
    WINUSB_BLOCKS = 2u,
    WINUSB_BLOCK_SIZE = 4096u,
    WINUSB_POOL_SIZE = 2560u,
#endif
};

_Static_assert((WINUSB_BLOCK_SIZE % UX_EX_BULK_MPS) == 0u,
               "WinUSB OUT block size must be a multiple of endpoint max packet size");

/* clang-format off */
#define WINUSB_CONFIG_DESC(bulk_mps)                                                               \
    UX_EX_CONFIG_DESC(WINUSB_CONFIG_TOTAL_LEN, 1u, 1u, 0u, 0x80u, 50u),                            \
    UX_EX_INTERFACE_DESC(0u, 0u, 2u, 0xFFu, 0x00u, 0x00u, 0u),                                     \
    UX_EX_ENDPOINT_DESC(WINUSB_EP_OUT, UX_BULK_ENDPOINT, (bulk_mps), 0u),                          \
    UX_EX_ENDPOINT_DESC(WINUSB_EP_IN, UX_BULK_ENDPOINT, (bulk_mps), 0u)

#ifdef WCH_USBX_FS
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE0Cu, 0x0103u, 1u, 2u, 3u, 1u),
    WINUSB_CONFIG_DESC(64u),
};
#else
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE0Cu, 0x0201u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0x00u, 0x00u, 0x00u, 1u),
    WINUSB_CONFIG_DESC(64u),
};

static UCHAR g_hs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE0Cu, 0x0201u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0x00u, 0x00u, 0x00u, 1u),
    WINUSB_CONFIG_DESC(512u),
};
#endif

/* 索引 0xEE 为 Microsoft OS 1.0 字符串描述符，末字节 0x20 指定厂商请求码。 */
static UCHAR g_string_framework[] =
    "\x09\x04\x01\x03" "WCH"
    "\x09\x04\x02\x14" "WCH USBX WinUSB Bulk"
    "\x09\x04\x03\x0a" "WCHWIN0201"
    "\x00\x00\xee\x08" "MSFT100\x20";
/* clang-format on */

/* Microsoft OS 1.0 Extended Compat ID Feature Descriptor (wIndex = 4) */
static const UCHAR g_ms_compat_id[40] = {
    40u, 0u, 0u, 0u, 0u, 1u, 4u, 0u, 1u, [16] = 0u, 1u, 'W', 'I', 'N', 'U', 'S', 'B'};

/* Microsoft OS 1.0 Extended Properties OS Descriptor (wIndex = 5, 142 B) */
static const struct
{
    UCHAR header[20];
    uint16_t property[20];
    UCHAR length[4];
    uint16_t guid[39];
} g_ms_ext_props = {
    .header = {142u, 0u, 0u, 0u, 0u, 1u, 5u, 0u, 1u, 0u, 132u, 0u, 0u, 0u, 1u, 0u, 0u, 0u, 40u, 0u},
    .property = u"DeviceInterfaceGUID",
    .length = {78u, 0u, 0u, 0u},
    .guid = u"{F7ADB823-FFAC-4625-A5EA-28D0368F363A}",
};
_Static_assert(sizeof(g_ms_ext_props) == 142u &&
                   sizeof(g_ms_ext_props) <= UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH,
               "Microsoft OS 1.0 feature descriptor must fit EP0 control buffer");

typedef struct
{
    _Alignas(4) UCHAR data[WINUSB_BLOCK_SIZE];
    ULONG length;
    ULONG session;
} winusb_block_t;

static struct
{
    UX_SLAVE_TRANSFER *in;
    UX_SLAVE_TRANSFER *out;
} g_bulk;

static UX_EX_POOL_ATTR UCHAR g_ux_pool[WINUSB_POOL_SIZE];
static UX_EX_DMA_ALIGN winusb_block_t g_blocks[WINUSB_BLOCKS];

static volatile UINT g_active;
static volatile ULONG g_generation;
static ULONG g_total_echoed;

static TX_SEMAPHORE g_connected_sem;
static TX_SEMAPHORE g_free_blocks;
static TX_SEMAPHORE g_ready_blocks;
static TX_THREAD g_rx_thread;
static TX_THREAD g_tx_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_rx_stack[UX_EX_STACK_MEDIUM];
static EXAMPLE_STACK_ALIGN UCHAR g_tx_stack[UX_EX_STACK_MEDIUM];

/** @brief 响应 Windows 主机的 Microsoft OS 1.0 厂商扩展描述符请求（wIndex 4/5）。 */
static UINT winusb_vendor_request(ULONG request, ULONG value, ULONG index, ULONG length,
                                  UCHAR *data, ULONG *size)
{
    const UX_SLAVE_ENDPOINT *ep0 =
        &_ux_system_slave->ux_system_slave_device.ux_slave_device_control_endpoint;
    UCHAR req_type = ep0->ux_slave_endpoint_transfer_request.ux_slave_transfer_request_setup[0];

    if (request != WINUSB_VENDOR_CODE || value != 0u || length == 0u)
    {
        return UX_INVALID_PARAMETER;
    }

    const void *desc = NULL;
    ULONG bytes = 0u;
    if (index == 4u && req_type == 0xC0u)
    {
        desc = g_ms_compat_id;
        bytes = sizeof(g_ms_compat_id);
    }
    else if (index == 5u && (req_type == 0xC1u || req_type == 0xC0u))
    {
        desc = &g_ms_ext_props;
        bytes = sizeof(g_ms_ext_props);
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

/** @brief 激活自定义 WinUSB 类实例，校验 EP1 OUT 与 EP2 IN 端点地址。 */
static UINT winusb_activate(UX_SLAVE_INTERFACE *interface_ptr)
{
    UX_SLAVE_ENDPOINT *out = interface_ptr->ux_slave_interface_first_endpoint;
    UX_SLAVE_ENDPOINT *in = out != UX_NULL ? out->ux_slave_endpoint_next_endpoint : UX_NULL;
    if (in == UX_NULL || out->ux_slave_endpoint_descriptor.bEndpointAddress != WINUSB_EP_OUT ||
        in->ux_slave_endpoint_descriptor.bEndpointAddress != WINUSB_EP_IN)
    {
        return UX_NO_CLASS_MATCH;
    }

    interface_ptr->ux_slave_interface_class_instance = &g_bulk;
    g_bulk.out = &out->ux_slave_endpoint_transfer_request;
    g_bulk.in = &in->ux_slave_endpoint_transfer_request;
    g_bulk.out->ux_slave_transfer_request_timeout = UX_EX_READ_TIMEOUT;

    g_active = 1u;
    ux_example_state_notify(UX_DEVICE_CONFIGURED);
    (void)tx_semaphore_ceiling_put(&g_connected_sem, 1u);
    EXAMPLE_LOG_INFO(TAG, "WinUSB Bulk activated (session=%lu)", g_generation);
    return UX_SUCCESS;
}

/** @brief 自定义 WinUSB 设备类入口函数，由 USBX 控制线程分派标准类命令。 */
static UINT winusb_class_entry(UX_SLAVE_CLASS_COMMAND *cmd)
{
    switch (cmd->ux_slave_class_command_request)
    {
    case UX_SLAVE_CLASS_COMMAND_INITIALIZE:
        cmd->ux_slave_class_command_class_ptr->ux_slave_class_instance = &g_bulk;
        return UX_SUCCESS;

    case UX_SLAVE_CLASS_COMMAND_QUERY:
        return cmd->ux_slave_class_command_class == 0xFFu ? UX_SUCCESS : UX_NO_CLASS_MATCH;

    case UX_SLAVE_CLASS_COMMAND_ACTIVATE:
        return winusb_activate((UX_SLAVE_INTERFACE *)cmd->ux_slave_class_command_interface);

    case UX_SLAVE_CLASS_COMMAND_DEACTIVATE:
        if (g_active)
        {
            g_active = 0u;
            ++g_generation;
            ux_device_stack_transfer_abort(g_bulk.in, UX_TRANSFER_BUS_RESET);
            ux_device_stack_transfer_abort(g_bulk.out, UX_TRANSFER_BUS_RESET);
            EXAMPLE_LOG_INFO(TAG, "WinUSB Bulk deactivated");
        }
        return UX_SUCCESS;

    case UX_SLAVE_CLASS_COMMAND_UNINITIALIZE:
        return UX_SUCCESS;

    default:
        return UX_FUNCTION_NOT_SUPPORTED;
    }
}

/** @brief 直接向底层端点提交零拷贝批量传输（slave_len == host_len，不追加多余 ZLP）。 */
static UINT winusb_transfer(UX_SLAVE_TRANSFER *req, UCHAR *data, ULONG size, ULONG *actual)
{
    req->ux_slave_transfer_request_data_pointer = data;
    UINT status = ux_device_stack_transfer_request(req, size, size);
    *actual = req->ux_slave_transfer_request_actual_length;
    return status;
}

/** @brief 等待 WinUSB 激活，按实际长度交付短包、满块或空闲前收到的整包。 */
static void receive_block(winusb_block_t *block)
{
    for (;;)
    {
        while (!g_active)
        {
            /* 枚举没有固定期限。若通知对应的接口已撤销，唤醒后继续等待下一次激活。 */
            EXAMPLE_CHECK(tx_semaphore_get(&g_connected_sem, TX_WAIT_FOREVER));
        }
        block->session = g_generation;
        block->length = 0u;
        UINT status = winusb_transfer(g_bulk.out, block->data, sizeof(block->data), &block->length);
        if (status != UX_SUCCESS && status != UX_TRANSFER_TIMEOUT)
        {
            tx_thread_sleep(1u);
            continue;
        }
        /* V317 超时也可能已收整包。空闲超时或单独的 ZLP 不产生回显块。 */
        if (block->length > 0u)
        {
            return;
        }
    }
}

static void rx_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    static UCHAR k_class_name[] = "WinUSB";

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
    EXAMPLE_CHECK(
        ux_device_stack_microsoft_extension_register(WINUSB_VENDOR_CODE, winusb_vendor_request));
    EXAMPLE_CHECK(
        ux_device_stack_class_register(k_class_name, winusb_class_entry, 1u, 0u, UX_NULL));
    EXAMPLE_CHECK(ux_example_dcd_start(40u));
    EXAMPLE_LOG_INFO(TAG, "USBX WinUSB Bulk ready (block=%u x %u)", WINUSB_BLOCK_SIZE,
                     WINUSB_BLOCKS);

    for (UINT idx = 0u;; idx = (idx + 1u) % WINUSB_BLOCKS)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_free_blocks, TX_WAIT_FOREVER));
        receive_block(&g_blocks[idx]);
        EXAMPLE_CHECK(tx_semaphore_put(&g_ready_blocks));
    }
}

static void tx_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (UINT idx = 0u;; idx = (idx + 1u) % WINUSB_BLOCKS)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&g_ready_blocks, TX_WAIT_FOREVER));
        winusb_block_t *block = &g_blocks[idx];
        ULONG sent = 0u;

        if (g_active && g_generation == block->session)
        {
            if (winusb_transfer(g_bulk.in, block->data, block->length, &sent) == UX_SUCCESS)
            {
                g_total_echoed += sent;
                example_platform_heartbeat(g_total_echoed);
            }
        }
        EXAMPLE_CHECK(tx_semaphore_put(&g_free_blocks));
    }
}

UINT example_init(void)
{
    UINT status = tx_semaphore_create(&g_connected_sem, "wu_conn", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_free_blocks, "wu_free", WINUSB_BLOCKS);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status = tx_semaphore_create(&g_ready_blocks, "wu_ready", 0u);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    status =
        tx_thread_create(&g_rx_thread, "wu_rx", rx_thread_entry, 0u, g_rx_stack, sizeof(g_rx_stack),
                         UX_EX_RX_PRIORITY, UX_EX_CTRL_PRIORITY, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    return tx_thread_create(&g_tx_thread, "wu_tx", tx_thread_entry, 0u, g_tx_stack,
                            sizeof(g_tx_stack), UX_EX_TX_PRIORITY, UX_EX_CTRL_PRIORITY,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
