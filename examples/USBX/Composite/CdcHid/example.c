/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief USBX 复合设备示例：CDC ACM 虚拟串口 + 自定义 HID 遥测报告（双线程并行服务）。
 * @details 配置包含 3 个接口与 4 个端点（仅 EP1 为 OUT，EP2/EP3/EP4 均为 IN）：
 *          - IAD 绑定接口 0/1 到 CDC ACM 类实例（EP1 OUT / EP2 IN / EP3 Notify IN）；
 *          - 接口 2 注册独立 HID 类实例（EP4 Interrupt IN，周期上报 8 字节遥测计数报告）；
 *          - CDC 线程回显串口数据，HID 线程周期发送心跳报告，两路并发互不阻塞。
 */
#include "ux_example_common.h"
#include "ux_device_class_cdc_acm.h"
#include "ux_device_class_hid.h"

#define TAG "UX_CDC_HID"

enum
{
    COMP_CDC_EP_OUT = 0x01u,
    COMP_CDC_EP_IN = 0x82u,
    COMP_CDC_EP_NOTIFY = 0x83u,
    COMP_HID_EP_IN = 0x84u,
    COMP_HID_MPS = 8u,
    COMP_HID_REPORT_LEN = 8u,
    COMP_CONFIG_TOTAL_LEN = 100u,
    COMP_CDC_FS_MPS = 64u,
    COMP_CDC_HS_MPS = 512u,
#ifdef WCH_USBX_H417
    COMP_POOL_SIZE = 24576u,
#else
    /* 4 端点 x 2 KiB + CDC 内部线程栈 2 KiB + HID 线程/队列 ~2 KiB + 结构体 ~1.5 KiB */
    COMP_POOL_SIZE = 15360u,
#endif
};

/* 8 字节自定义 Vendor HID 输入报告描述符（22 字节），不会干扰主机键盘/鼠标焦点。 */
/* clang-format off */
static UCHAR g_hid_report_desc[] = {
    0x06u, 0x00u, 0xFFu, /* Usage Page (Vendor Defined 0xFF00) */
    0x09u, 0x01u,        /* Usage (Telemetry Input) */
    0xA1u, 0x01u,        /* Collection (Application) */
    0x15u, 0x00u,        /*   Logical Minimum (0) */
    0x26u, 0xFFu, 0x00u, /*   Logical Maximum (255) */
    0x75u, 0x08u,        /*   Report Size (8 bits) */
    0x95u, COMP_HID_REPORT_LEN, /* Report Count (8 bytes) */
    0x09u, 0x01u,        /*   Usage (Telemetry Data) */
    0x81u, 0x02u,        /*   Input (Data, Variable, Absolute) */
    0xC0u                /* End Collection */
};
_Static_assert(sizeof(g_hid_report_desc) == 21u, "Composite HID report descriptor length");

#define COMP_CDC_HID_CONFIG_DESC(bulk_mps, cdc_int, hid_int)                                       \
    UX_EX_CONFIG_DESC(COMP_CONFIG_TOTAL_LEN, 3u, 1u, 0u, 0x80u, 50u),                              \
    /* 功能 1：CDC ACM（IAD 覆盖接口 0 与接口 1） */                                                 \
    UX_EX_IAD_DESC(0u, 2u, 0x02u, 0x02u, 0x01u, 0u),                                               \
    UX_EX_INTERFACE_DESC(0u, 0u, 1u, 0x02u, 0x02u, 0x01u, 0u),                                     \
    UX_EX_CDC_FUNC_DESCS(0u, 1u),                                                                  \
    UX_EX_ENDPOINT_DESC(COMP_CDC_EP_NOTIFY, UX_INTERRUPT_ENDPOINT, 16u, (cdc_int)),                \
    UX_EX_INTERFACE_DESC(1u, 0u, 2u, 0x0Au, 0x00u, 0x00u, 0u),                                     \
    UX_EX_ENDPOINT_DESC(COMP_CDC_EP_OUT, UX_BULK_ENDPOINT, (bulk_mps), 0u),                        \
    UX_EX_ENDPOINT_DESC(COMP_CDC_EP_IN, UX_BULK_ENDPOINT, (bulk_mps), 0u),                         \
    /* 功能 2：独立 HID 接口 2 */                                                                   \
    UX_EX_INTERFACE_DESC(2u, 0u, 1u, UX_DEVICE_CLASS_HID_CLASS, 0x00u, 0x00u, 0u),                 \
    UX_EX_HID_DESC(sizeof(g_hid_report_desc)),                                                     \
    UX_EX_ENDPOINT_DESC(COMP_HID_EP_IN, UX_INTERRUPT_ENDPOINT, COMP_HID_MPS, (hid_int))

#ifdef WCH_USBX_FS
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0xEFu, 0x02u, 0x01u, UX_EX_VID_WCH, 0xFE60u, 0x0100u, 1u, 2u, 3u, 1u),
    COMP_CDC_HID_CONFIG_DESC(COMP_CDC_FS_MPS, 16u, 10u),
};
_Static_assert(sizeof(g_fs_framework) == 18u + COMP_CONFIG_TOTAL_LEN, "FS CDC+HID size");
#else
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0xEFu, 0x02u, 0x01u, UX_EX_VID_WCH, 0xFE60u, 0x0100u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0xEFu, 0x02u, 0x01u, 1u),
    COMP_CDC_HID_CONFIG_DESC(COMP_CDC_FS_MPS, 16u, 10u),
};

static UCHAR g_hs_framework[] = {
    UX_EX_DEVICE_DESC(0xEFu, 0x02u, 0x01u, UX_EX_VID_WCH, 0xFE60u, 0x0100u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0xEFu, 0x02u, 0x01u, 1u),
    COMP_CDC_HID_CONFIG_DESC(COMP_CDC_HS_MPS, 8u, 7u),
};
_Static_assert(sizeof(g_hs_framework) == 18u + 10u + COMP_CONFIG_TOTAL_LEN, "HS CDC+HID size");
#endif

static UCHAR g_string_framework[] =
    "\x09\x04\x01\x03" "WCH"
    "\x09\x04\x02\x10" "WCH USBX CDC+HID"
    "\x09\x04\x03\x0a" "WCHCH00100";
/* clang-format on */

static UX_EX_POOL_ATTR UCHAR g_ux_pool[COMP_POOL_SIZE];
static _Alignas(4) UCHAR g_cdc_buf[COMP_CDC_HS_MPS];

static UX_SLAVE_CLASS_CDC_ACM *volatile g_cdc;
static UX_SLAVE_CLASS_HID *volatile g_hid;
static volatile ULONG g_cdc_bytes;
static volatile ULONG g_hid_reports;

static TX_THREAD g_cdc_thread;
static TX_THREAD g_hid_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_cdc_stack[UX_EX_STACK_SMALL];
static EXAMPLE_STACK_ALIGN UCHAR g_hid_stack[UX_EX_STACK_SMALL];

static void comp_cdc_activate(VOID *instance)
{
    UX_SLAVE_CLASS_CDC_ACM *cdc = (UX_SLAVE_CLASS_CDC_ACM *)instance;
    (void)ux_device_class_cdc_acm_ioctl(cdc, UX_SLAVE_CLASS_CDC_ACM_IOCTL_SET_READ_TIMEOUT,
                                        (VOID *)(uintptr_t)UX_EX_READ_TIMEOUT);
    g_cdc = cdc;
    ux_example_state_notify(UX_DEVICE_CONFIGURED);
    EXAMPLE_LOG_INFO(TAG, "Composite CDC activated");
}

static void comp_cdc_deactivate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    g_cdc = UX_NULL;
    EXAMPLE_LOG_INFO(TAG, "Composite CDC deactivated");
}

static void comp_hid_activate(VOID *instance)
{
    g_hid = (UX_SLAVE_CLASS_HID *)instance;
    EXAMPLE_LOG_INFO(TAG, "Composite HID activated");
}

static void comp_hid_deactivate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    g_hid = UX_NULL;
    EXAMPLE_LOG_INFO(TAG, "Composite HID deactivated");
}

/** @brief CDC 服务线程：完成协议栈与双类注册、启动 DCD 后持续执行串口回显。 */
static void cdc_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    static UX_SLAVE_CLASS_CDC_ACM_PARAMETER cdc_param = {
        .ux_slave_class_cdc_acm_instance_activate = comp_cdc_activate,
        .ux_slave_class_cdc_acm_instance_deactivate = comp_cdc_deactivate,
        .ux_slave_class_cdc_acm_parameter_change = UX_NULL,
    };

    static UX_SLAVE_CLASS_HID_PARAMETER hid_param = {
        .ux_slave_class_hid_instance_activate = comp_hid_activate,
        .ux_slave_class_hid_instance_deactivate = comp_hid_deactivate,
        .ux_device_class_hid_parameter_report_address = g_hid_report_desc,
        .ux_device_class_hid_parameter_report_id = UX_FALSE,
        .ux_device_class_hid_parameter_report_length = sizeof(g_hid_report_desc),
        .ux_device_class_hid_parameter_callback = UX_NULL,
        .ux_device_class_hid_parameter_get_callback = UX_NULL,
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
    EXAMPLE_CHECK(ux_device_stack_class_register(
        _ux_system_slave_class_cdc_acm_name, ux_device_class_cdc_acm_entry, 1u, 0u, &cdc_param));
    EXAMPLE_CHECK(ux_device_stack_class_register(_ux_system_slave_class_hid_name,
                                                 ux_device_class_hid_entry, 1u, 2u, &hid_param));
    EXAMPLE_CHECK(ux_example_dcd_start(40u));
    EXAMPLE_LOG_INFO(TAG, "USBX Composite CDC+HID ready");

    for (;;)
    {
        UX_SLAVE_CLASS_CDC_ACM *cdc = g_cdc;
        if (cdc == UX_NULL)
        {
            tx_thread_sleep(example_ms_to_ticks(50u));
            continue;
        }

        /* USBX 拷贝模式按包提交 OUT。每次只读一个协商包长，避免满包后等待下一包。 */
        ULONG packet_size = (_ux_system_slave->ux_system_slave_speed == UX_HIGH_SPEED_DEVICE)
                                ? COMP_CDC_HS_MPS
                                : COMP_CDC_FS_MPS;
        ULONG actual = 0u;
        UINT status = ux_device_class_cdc_acm_read(cdc, g_cdc_buf, packet_size, &actual);
        if ((status == UX_SUCCESS || status == UX_TRANSFER_TIMEOUT) && actual > 0u)
        {
            ULONG sent = 0u;
            if (ux_device_class_cdc_acm_write(cdc, g_cdc_buf, actual, &sent) == UX_SUCCESS)
            {
                g_cdc_bytes += sent;
                example_platform_heartbeat(g_cdc_bytes + g_hid_reports);
            }
        }
        else if (status != UX_TRANSFER_TIMEOUT)
        {
            tx_thread_sleep(example_ms_to_ticks(10u));
        }
    }
}

/** @brief HID 服务线程：与 CDC 并行运行，每 1 秒上报一次含 CDC/HID 统计的 8 字节遥测报告。 */
static void hid_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (;;)
    {
        UX_SLAVE_CLASS_HID *hid = g_hid;
        if (hid != UX_NULL)
        {
            UX_SLAVE_CLASS_HID_EVENT event;
            memset(&event, 0, sizeof(event));
            event.ux_device_class_hid_event_length = COMP_HID_REPORT_LEN;
            ULONG seq = g_hid_reports + 1u;
            ULONG bytes = g_cdc_bytes;
            event.ux_device_class_hid_event_buffer[0] = (UCHAR)(seq & 0xFFu);
            event.ux_device_class_hid_event_buffer[1] = (UCHAR)((seq >> 8) & 0xFFu);
            event.ux_device_class_hid_event_buffer[2] = (UCHAR)((seq >> 16) & 0xFFu);
            event.ux_device_class_hid_event_buffer[3] = (UCHAR)((seq >> 24) & 0xFFu);
            event.ux_device_class_hid_event_buffer[4] = (UCHAR)(bytes & 0xFFu);
            event.ux_device_class_hid_event_buffer[5] = (UCHAR)((bytes >> 8) & 0xFFu);
            event.ux_device_class_hid_event_buffer[6] = (UCHAR)((bytes >> 16) & 0xFFu);
            event.ux_device_class_hid_event_buffer[7] = (UCHAR)((bytes >> 24) & 0xFFu);

            if (ux_device_class_hid_event_set(hid, &event) == UX_SUCCESS)
            {
                g_hid_reports = seq;
                example_platform_heartbeat(g_cdc_bytes + g_hid_reports);
            }
            tx_thread_sleep(example_ms_to_ticks(1000u));
        }
        else
        {
            tx_thread_sleep(example_ms_to_ticks(100u));
        }
    }
}

UINT example_init(void)
{
    UINT status = tx_thread_create(&g_cdc_thread, "comp_cdc", cdc_thread_entry, 0u, g_cdc_stack,
                                   sizeof(g_cdc_stack), UX_EX_RX_PRIORITY, UX_EX_CTRL_PRIORITY,
                                   TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
    {
        return status;
    }
    return tx_thread_create(&g_hid_thread, "comp_hid", hid_thread_entry, 0u, g_hid_stack,
                            sizeof(g_hid_stack), UX_EX_WORKER_PRIORITY, UX_EX_CTRL_PRIORITY,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
