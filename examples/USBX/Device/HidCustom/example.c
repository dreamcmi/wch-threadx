/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief USBX 自定义 HID 双向数据收发示例：Interrupt OUT 接收报告并通过 Interrupt IN 回显。
 * @details 同时支持控制管道 SET_REPORT / GET_REPORT（Feature/Output 报告读写）。
 *          OUT 端点最大包长固定 64 B（兼容 WCH USBFS 强制 64 B OUT 约束），IN 端点 32 B
 *          （匹配 USBX 默认 UX_DEVICE_CLASS_HID_EVENT_BUFFER_LENGTH = 32 B）。
 */
#include "ux_example_common.h"
#include "ux_device_class_hid.h"

#define TAG "UX_HID_CUSTOM"

enum
{
    HID_CUSTOM_EP_OUT = 0x01u,
    HID_CUSTOM_EP_IN = 0x82u,
    HID_CUSTOM_OUT_MPS = 64u,
    HID_CUSTOM_IN_MPS = 32u,
    HID_CUSTOM_REPORT_LEN = 32u,
    HID_CUSTOM_CONFIG_TOTAL_LEN = 41u,
#ifdef WCH_USBX_H417
    HID_CUSTOM_POOL_SIZE = 16384u,
#else
    HID_CUSTOM_POOL_SIZE = 9216u,
#endif
};

_Static_assert(HID_CUSTOM_REPORT_LEN <= UX_DEVICE_CLASS_HID_EVENT_BUFFER_LENGTH,
               "HID custom report must fit UX_DEVICE_CLASS_HID_EVENT_BUFFER_LENGTH");

/* 自定义 Vendor HID 报告描述符（29 字节）：
 * 32 字节 Input 报告 + 32 字节 Output 报告 + 32 字节 Feature 报告（不使用 Report ID）。
 */
/* clang-format off */
static UCHAR g_custom_report_desc[] = {
    0x06u, 0x00u, 0xFFu, /* Usage Page (Vendor Defined 0xFF00) */
    0x09u, 0x01u,        /* Usage (Vendor Usage 1) */
    0xA1u, 0x01u,        /* Collection (Application) */
    0x15u, 0x00u,        /*   Logical Minimum (0) */
    0x26u, 0xFFu, 0x00u, /*   Logical Maximum (255) */
    0x75u, 0x08u,        /*   Report Size (8 bits) */
    0x95u, HID_CUSTOM_REPORT_LEN, /* Report Count (32 bytes) */
    0x09u, 0x01u,        /*   Usage (Vendor Input) */
    0x81u, 0x02u,        /*   Input (Data, Variable, Absolute) */
    0x09u, 0x02u,        /*   Usage (Vendor Output) */
    0x91u, 0x02u,        /*   Output (Data, Variable, Absolute) */
    0x09u, 0x03u,        /*   Usage (Vendor Feature) */
    0xB1u, 0x02u,        /*   Feature (Data, Variable, Absolute) */
    0xC0u                /* End Collection */
};
_Static_assert(sizeof(g_custom_report_desc) == 29u, "Custom HID report descriptor size");

#define HID_CUSTOM_CONFIG_DESC(int_interval)                                                       \
    UX_EX_CONFIG_DESC(HID_CUSTOM_CONFIG_TOTAL_LEN, 1u, 1u, 0u, 0x80u, 50u),                        \
    UX_EX_INTERFACE_DESC(0u, 0u, 2u, UX_DEVICE_CLASS_HID_CLASS, 0x00u, 0x00u, 0u),                 \
    UX_EX_HID_DESC(sizeof(g_custom_report_desc)),                                                  \
    UX_EX_ENDPOINT_DESC(HID_CUSTOM_EP_OUT, UX_INTERRUPT_ENDPOINT, HID_CUSTOM_OUT_MPS,              \
                        (int_interval)),                                                           \
    UX_EX_ENDPOINT_DESC(HID_CUSTOM_EP_IN, UX_INTERRUPT_ENDPOINT, HID_CUSTOM_IN_MPS,                \
                        (int_interval))

#ifdef WCH_USBX_FS
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE12u, 0x0100u, 1u, 2u, 3u, 1u),
    HID_CUSTOM_CONFIG_DESC(4u),
};
#else
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE12u, 0x0100u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0x00u, 0x00u, 0x00u, 1u),
    HID_CUSTOM_CONFIG_DESC(4u),
};

static UCHAR g_hs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE12u, 0x0100u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0x00u, 0x00u, 0x00u, 1u),
    HID_CUSTOM_CONFIG_DESC(6u),
};
#endif

static UCHAR g_string_framework[] =
    "\x09\x04\x01\x03" "WCH"
    "\x09\x04\x02\x13" "WCH USBX HID Custom"
    "\x09\x04\x03\x0a" "WCHHD00100";
/* clang-format on */

static UX_EX_POOL_ATTR UCHAR g_ux_pool[HID_CUSTOM_POOL_SIZE];
static UX_SLAVE_CLASS_HID *volatile g_hid;
static UCHAR g_feature_report[HID_CUSTOM_REPORT_LEN];
static _Alignas(4) UCHAR g_rx_buf[HID_CUSTOM_OUT_MPS];

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[UX_EX_STACK_MEDIUM];

static void hid_custom_activate(VOID *instance)
{
    g_hid = (UX_SLAVE_CLASS_HID *)instance;
    ux_example_state_notify(UX_DEVICE_CONFIGURED);
    EXAMPLE_LOG_INFO(TAG, "Custom HID activated (OUT=0x%02x IN=0x%02x)", HID_CUSTOM_EP_OUT,
                     HID_CUSTOM_EP_IN);
}

static void hid_custom_deactivate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    g_hid = UX_NULL;
    EXAMPLE_LOG_INFO(TAG, "Custom HID deactivated");
}

/** @brief 控制管道 SET_REPORT 回调：保存 Feature 报告或直接通过 Interrupt IN 回显 Output 报告。 */
static UINT hid_custom_set_report(UX_SLAVE_CLASS_HID *hid, UX_SLAVE_CLASS_HID_EVENT *event)
{
    ULONG copy_len = event->ux_device_class_hid_event_length;
    if (copy_len > sizeof(g_feature_report))
    {
        copy_len = sizeof(g_feature_report);
    }

    if (event->ux_device_class_hid_event_report_type == UX_DEVICE_CLASS_HID_REPORT_TYPE_FEATURE)
    {
        memcpy(g_feature_report, event->ux_device_class_hid_event_buffer, copy_len);
        EXAMPLE_LOG_INFO(TAG, "SET_REPORT(Feature) len=%lu", copy_len);
        return UX_SUCCESS;
    }

    /* 控制管道下发 Output 报告时也回显一份到 Interrupt IN。 */
    UX_SLAVE_CLASS_HID_EVENT reply;
    memset(&reply, 0, sizeof(reply));
    reply.ux_device_class_hid_event_length = HID_CUSTOM_REPORT_LEN;
    memcpy(reply.ux_device_class_hid_event_buffer, event->ux_device_class_hid_event_buffer,
           copy_len);
    (void)ux_device_class_hid_event_set(hid, &reply);
    return UX_SUCCESS;
}

/** @brief 控制管道 GET_REPORT 回调：返回缓存的 Feature 报告。 */
static UINT hid_custom_get_report(UX_SLAVE_CLASS_HID *hid, UX_SLAVE_CLASS_HID_EVENT *event)
{
    EXAMPLE_UNUSED(hid);
    event->ux_device_class_hid_event_length = sizeof(g_feature_report);
    memcpy(event->ux_device_class_hid_event_buffer, g_feature_report, sizeof(g_feature_report));
    return UX_SUCCESS;
}

/** @brief 工作线程入口：通过 ux_device_class_hid_read() 阻塞接收 Interrupt OUT 并回显至 IN。 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    for (UINT i = 0u; i < sizeof(g_feature_report); ++i)
    {
        g_feature_report[i] = (UCHAR)(0xA0u + i);
    }

    static UX_SLAVE_CLASS_HID_PARAMETER hid_param = {
        .ux_slave_class_hid_instance_activate = hid_custom_activate,
        .ux_slave_class_hid_instance_deactivate = hid_custom_deactivate,
        .ux_device_class_hid_parameter_report_address = g_custom_report_desc,
        .ux_device_class_hid_parameter_report_id = UX_FALSE,
        .ux_device_class_hid_parameter_report_length = sizeof(g_custom_report_desc),
        .ux_device_class_hid_parameter_callback = hid_custom_set_report,
        .ux_device_class_hid_parameter_get_callback = hid_custom_get_report,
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
    EXAMPLE_CHECK(ux_device_stack_class_register(_ux_system_slave_class_hid_name,
                                                 ux_device_class_hid_entry, 1u, 0u, &hid_param));
    EXAMPLE_CHECK(ux_example_dcd_start(0u));
    EXAMPLE_LOG_INFO(TAG, "USBX Custom HID ready (32-byte reports)");

    ULONG packet_count = 0u;
    for (;;)
    {
        UX_SLAVE_CLASS_HID *hid = g_hid;
        if (hid == UX_NULL)
        {
            tx_thread_sleep(example_ms_to_ticks(50u));
            continue;
        }

        ULONG actual_len = 0u;
        UINT status = ux_device_class_hid_read(hid, g_rx_buf, sizeof(g_rx_buf), &actual_len);
        if (status == UX_SUCCESS && actual_len > 0u)
        {
            UX_SLAVE_CLASS_HID_EVENT reply;
            memset(&reply, 0, sizeof(reply));
            ULONG copy_len =
                actual_len > HID_CUSTOM_REPORT_LEN ? HID_CUSTOM_REPORT_LEN : actual_len;
            reply.ux_device_class_hid_event_length = HID_CUSTOM_REPORT_LEN;
            memcpy(reply.ux_device_class_hid_event_buffer, g_rx_buf, copy_len);

            if (ux_device_class_hid_event_set(hid, &reply) == UX_SUCCESS)
            {
                ++packet_count;
                example_platform_heartbeat(packet_count);
                EXAMPLE_LOG_INFO(TAG, "echo report #%lu len=%lu first=0x%02x", packet_count,
                                 actual_len, (UINT)g_rx_buf[0]);
            }
        }
        else
        {
            tx_thread_sleep(example_ms_to_ticks(10u));
        }
    }
}

UINT example_init(void)
{
    return tx_thread_create(&g_worker_thread, "hid_cust", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), UX_EX_WORKER_PRIORITY, UX_EX_CTRL_PRIORITY,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
