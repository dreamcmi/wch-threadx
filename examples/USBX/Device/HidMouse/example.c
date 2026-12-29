/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief USBX HID Mouse 鼠标设备示例：注册标准鼠标报告描述符并按方形轨迹周期移动光标。
 */
#include "ux_example_common.h"
#include "ux_device_class_hid.h"

#define TAG "UX_HID_MS"

enum
{
    HID_MS_EP_IN = 0x81u,
    HID_MS_MPS = 8u,
    HID_MS_CONFIG_TOTAL_LEN = 34u,
#ifdef WCH_USBX_H417
    HID_MS_POOL_SIZE = 16384u,
#else
    HID_MS_POOL_SIZE = 7168u,
#endif
};

/* 标准 USB HID 3 键 + X/Y + 滚轮鼠标报告描述符（52 字节）：
 * 输入报告 4 字节 = [0] 按键位图 (bit0 左 / bit1 右 / bit2 中), [1] dX, [2] dY, [3] dWheel。
 */
/* clang-format off */
static UCHAR g_mouse_report_desc[] = {
    0x05u, 0x01u, /* Usage Page (Generic Desktop) */
    0x09u, 0x02u, /* Usage (Mouse) */
    0xA1u, 0x01u, /* Collection (Application) */
    0x09u, 0x01u, /*   Usage (Pointer) */
    0xA1u, 0x00u, /*   Collection (Physical) */
    0x05u, 0x09u, /*     Usage Page (Buttons) */
    0x19u, 0x01u, /*     Usage Minimum (Button 1) */
    0x29u, 0x03u, /*     Usage Maximum (Button 3) */
    0x15u, 0x00u, /*     Logical Minimum (0) */
    0x25u, 0x01u, /*     Logical Maximum (1) */
    0x95u, 0x03u, /*     Report Count (3) */
    0x75u, 0x01u, /*     Report Size (1) */
    0x81u, 0x02u, /*     Input (Data, Variable, Absolute) - 3 buttons */
    0x95u, 0x01u, /*     Report Count (1) */
    0x75u, 0x05u, /*     Report Size (5) */
    0x81u, 0x01u, /*     Input (Constant) - 5-bit padding */
    0x05u, 0x01u, /*     Usage Page (Generic Desktop) */
    0x09u, 0x30u, /*     Usage (X) */
    0x09u, 0x31u, /*     Usage (Y) */
    0x09u, 0x38u, /*     Usage (Wheel) */
    0x15u, 0x81u, /*     Logical Minimum (-127) */
    0x25u, 0x7Fu, /*     Logical Maximum (127) */
    0x75u, 0x08u, /*     Report Size (8) */
    0x95u, 0x03u, /*     Report Count (3) */
    0x81u, 0x06u, /*     Input (Data, Variable, Relative) */
    0xC0u,        /*   End Collection */
    0xC0u         /* End Collection */
};
_Static_assert(sizeof(g_mouse_report_desc) == 52u, "HID mouse report descriptor length");

#define HID_MS_CONFIG_DESC(int_interval)                                                           \
    UX_EX_CONFIG_DESC(HID_MS_CONFIG_TOTAL_LEN, 1u, 1u, 0u, 0xA0u, 50u),                            \
    UX_EX_INTERFACE_DESC(0u, 0u, 1u, UX_DEVICE_CLASS_HID_CLASS, 0x01u, 0x02u, 0u),                 \
    UX_EX_HID_DESC(sizeof(g_mouse_report_desc)),                                                   \
    UX_EX_ENDPOINT_DESC(HID_MS_EP_IN, UX_INTERRUPT_ENDPOINT, HID_MS_MPS, (int_interval))

#ifdef WCH_USBX_FS
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE11u, 0x0100u, 1u, 2u, 3u, 1u),
    HID_MS_CONFIG_DESC(10u),
};
#else
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE11u, 0x0100u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0x00u, 0x00u, 0x00u, 1u),
    HID_MS_CONFIG_DESC(10u),
};

static UCHAR g_hs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE11u, 0x0100u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0x00u, 0x00u, 0x00u, 1u),
    HID_MS_CONFIG_DESC(7u),
};
#endif

static UCHAR g_string_framework[] =
    "\x09\x04\x01\x03" "WCH"
    "\x09\x04\x02\x12" "WCH USBX HID Mouse"
    "\x09\x04\x03\x0a" "WCHMS00100";
/* clang-format on */

static UX_EX_POOL_ATTR UCHAR g_ux_pool[HID_MS_POOL_SIZE];
static UX_SLAVE_CLASS_HID *volatile g_hid;
static UCHAR g_last_report[4];

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[UX_EX_STACK_SMALL];

static void hid_ms_activate(VOID *instance)
{
    g_hid = (UX_SLAVE_CLASS_HID *)instance;
    ux_example_state_notify(UX_DEVICE_CONFIGURED);
    EXAMPLE_LOG_INFO(TAG, "HID Mouse activated");
}

static void hid_ms_deactivate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    g_hid = UX_NULL;
    EXAMPLE_LOG_INFO(TAG, "HID Mouse deactivated");
}

static UINT hid_ms_get_report(UX_SLAVE_CLASS_HID *hid, UX_SLAVE_CLASS_HID_EVENT *event)
{
    EXAMPLE_UNUSED(hid);
    event->ux_device_class_hid_event_length = sizeof(g_last_report);
    memcpy(event->ux_device_class_hid_event_buffer, g_last_report, sizeof(g_last_report));
    return UX_SUCCESS;
}

/** @brief 工作线程入口：每 250 ms 按右/下/左/上四边小幅移动光标（不按下任何按键）。 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    static UX_SLAVE_CLASS_HID_PARAMETER hid_param = {
        .ux_slave_class_hid_instance_activate = hid_ms_activate,
        .ux_slave_class_hid_instance_deactivate = hid_ms_deactivate,
        .ux_device_class_hid_parameter_report_address = g_mouse_report_desc,
        .ux_device_class_hid_parameter_report_id = UX_FALSE,
        .ux_device_class_hid_parameter_report_length = sizeof(g_mouse_report_desc),
        .ux_device_class_hid_parameter_callback = UX_NULL,
        .ux_device_class_hid_parameter_get_callback = hid_ms_get_report,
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
    EXAMPLE_LOG_INFO(TAG, "USBX HID Mouse ready");

    static const int8_t dx_table[4] = {12, 0, -12, 0};
    static const int8_t dy_table[4] = {0, 12, 0, -12};
    UINT step = 0u;
    ULONG reports = 0u;

    for (;;)
    {
        UX_SLAVE_CLASS_HID *hid = g_hid;
        if (hid != UX_NULL)
        {
            UX_SLAVE_CLASS_HID_EVENT event;
            memset(&event, 0, sizeof(event));
            event.ux_device_class_hid_event_length = 4u;
            event.ux_device_class_hid_event_buffer[0] = 0u; /* 按键保持释放，避免误点击 */
            event.ux_device_class_hid_event_buffer[1] = (UCHAR)dx_table[step & 3u];
            event.ux_device_class_hid_event_buffer[2] = (UCHAR)dy_table[step & 3u];
            event.ux_device_class_hid_event_buffer[3] = 0u; /* 滚轮 0 */
            memcpy(g_last_report, event.ux_device_class_hid_event_buffer, sizeof(g_last_report));

            if (ux_device_class_hid_event_set(hid, &event) == UX_SUCCESS)
            {
                ++reports;
                example_platform_heartbeat(reports);
                if ((reports % 4u) == 0u)
                {
                    EXAMPLE_LOG_INFO(TAG, "square cycle completed, total_reports=%lu", reports);
                }
                ++step;
            }
            tx_thread_sleep(example_ms_to_ticks(250u));
        }
        else
        {
            tx_thread_sleep(example_ms_to_ticks(100u));
        }
    }
}

UINT example_init(void)
{
    return tx_thread_create(&g_worker_thread, "hid_ms", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), UX_EX_WORKER_PRIORITY, UX_EX_CTRL_PRIORITY,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
