/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief USBX HID Keyboard 设备示例：注册标准键盘报告描述符并周期发送按键与释放报告。
 */
#include "ux_example_common.h"
#include "ux_device_class_hid.h"

#define TAG "UX_HID_KB"

enum
{
    HID_KB_EP_IN = 0x81u,
    HID_KB_MPS = 8u,
    HID_KB_CONFIG_TOTAL_LEN = 34u,
#ifdef WCH_USBX_H417
    HID_KB_POOL_SIZE = 16384u,
#else
    HID_KB_POOL_SIZE = 7168u,
#endif
};

/* 标准 USB HID Boot 键盘报告描述符（63 字节）：
 * 输入报告 8 字节 = 1B 修饰键 + 1B 保留 + 6B 普通键码；
 * 输出报告 1 字节 = 5 位 LED 状态（Num/Caps/Scroll/Compose/Kana）+ 3 位填充。
 */
/* clang-format off */
static UCHAR g_kb_report_desc[] = {
    0x05u, 0x01u, /* Usage Page (Generic Desktop) */
    0x09u, 0x06u, /* Usage (Keyboard) */
    0xA1u, 0x01u, /* Collection (Application) */
    0x05u, 0x07u, /*   Usage Page (Key Codes) */
    0x19u, 0xE0u, /*   Usage Minimum (Left Control) */
    0x29u, 0xE7u, /*   Usage Maximum (Right GUI) */
    0x15u, 0x00u, /*   Logical Minimum (0) */
    0x25u, 0x01u, /*   Logical Maximum (1) */
    0x75u, 0x01u, /*   Report Size (1) */
    0x95u, 0x08u, /*   Report Count (8) */
    0x81u, 0x02u, /*   Input (Data, Variable, Absolute) - Modifier byte */
    0x95u, 0x01u, /*   Report Count (1) */
    0x75u, 0x08u, /*   Report Size (8) */
    0x81u, 0x01u, /*   Input (Constant) - Reserved byte */
    0x95u, 0x05u, /*   Report Count (5) */
    0x75u, 0x01u, /*   Report Size (1) */
    0x05u, 0x08u, /*   Usage Page (LEDs) */
    0x19u, 0x01u, /*   Usage Minimum (Num Lock) */
    0x29u, 0x05u, /*   Usage Maximum (Kana) */
    0x91u, 0x02u, /*   Output (Data, Variable, Absolute) - LED report */
    0x95u, 0x01u, /*   Report Count (1) */
    0x75u, 0x03u, /*   Report Size (3) */
    0x91u, 0x01u, /*   Output (Constant) - LED padding */
    0x95u, 0x06u, /*   Report Count (6) */
    0x75u, 0x08u, /*   Report Size (8) */
    0x15u, 0x00u, /*   Logical Minimum (0) */
    0x25u, 0x65u, /*   Logical Maximum (101) */
    0x05u, 0x07u, /*   Usage Page (Key Codes) */
    0x19u, 0x00u, /*   Usage Minimum (0) */
    0x29u, 0x65u, /*   Usage Maximum (101) */
    0x81u, 0x00u, /*   Input (Data, Array) - 6 keycodes */
    0xC0u         /* End Collection */
};
_Static_assert(sizeof(g_kb_report_desc) == 63u, "HID keyboard report descriptor length");

#define HID_KB_CONFIG_DESC(int_interval)                                                           \
    UX_EX_CONFIG_DESC(HID_KB_CONFIG_TOTAL_LEN, 1u, 1u, 0u, 0xA0u, 50u),                            \
    UX_EX_INTERFACE_DESC(0u, 0u, 1u, UX_DEVICE_CLASS_HID_CLASS, 0x01u, 0x01u, 0u),                 \
    UX_EX_HID_DESC(sizeof(g_kb_report_desc)),                                                      \
    UX_EX_ENDPOINT_DESC(HID_KB_EP_IN, UX_INTERRUPT_ENDPOINT, HID_KB_MPS, (int_interval))

#ifdef WCH_USBX_FS
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE10u, 0x0100u, 1u, 2u, 3u, 1u),
    HID_KB_CONFIG_DESC(10u),
};
#else
static UCHAR g_fs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE10u, 0x0100u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0x00u, 0x00u, 0x00u, 1u),
    HID_KB_CONFIG_DESC(10u),
};

static UCHAR g_hs_framework[] = {
    UX_EX_DEVICE_DESC(0x00u, 0x00u, 0x00u, UX_EX_VID_WCH, 0xFE10u, 0x0100u, 1u, 2u, 3u, 1u),
    UX_EX_QUALIFIER_DESC(0x00u, 0x00u, 0x00u, 1u),
    HID_KB_CONFIG_DESC(7u),
};
#endif

static UCHAR g_string_framework[] =
    "\x09\x04\x01\x03" "WCH"
    "\x09\x04\x02\x15" "WCH USBX HID Keyboard"
    "\x09\x04\x03\x0a" "WCHKB00100";
/* clang-format on */

static UX_EX_POOL_ATTR UCHAR g_ux_pool[HID_KB_POOL_SIZE];
static UX_SLAVE_CLASS_HID *volatile g_hid;
static volatile UCHAR g_led_state;
static UCHAR g_last_input_report[8];

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[UX_EX_STACK_SMALL];

static void hid_kb_activate(VOID *instance)
{
    g_hid = (UX_SLAVE_CLASS_HID *)instance;
    ux_example_state_notify(UX_DEVICE_CONFIGURED);
    EXAMPLE_LOG_INFO(TAG, "HID Keyboard activated");
}

static void hid_kb_deactivate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    g_hid = UX_NULL;
    EXAMPLE_LOG_INFO(TAG, "HID Keyboard deactivated");
}

/** @brief 响应主机 SET_REPORT（键盘 LED 状态，如 NumLock/CapsLock/ScrollLock）。 */
static UINT hid_kb_set_report(UX_SLAVE_CLASS_HID *hid, UX_SLAVE_CLASS_HID_EVENT *event)
{
    EXAMPLE_UNUSED(hid);
    if (event->ux_device_class_hid_event_length >= 1u)
    {
        g_led_state = event->ux_device_class_hid_event_buffer[0];
        EXAMPLE_LOG_INFO(TAG, "host LED state=0x%02x (Num=%u Caps=%u Scroll=%u)", (UINT)g_led_state,
                         (UINT)(g_led_state & 0x01u), (UINT)((g_led_state >> 1) & 0x01u),
                         (UINT)((g_led_state >> 2) & 0x01u));
    }
    return UX_SUCCESS;
}

/** @brief 响应主机 GET_REPORT 请求，返回最近一次按键输入报告。 */
static UINT hid_kb_get_report(UX_SLAVE_CLASS_HID *hid, UX_SLAVE_CLASS_HID_EVENT *event)
{
    EXAMPLE_UNUSED(hid);
    event->ux_device_class_hid_event_length = sizeof(g_last_input_report);
    memcpy(event->ux_device_class_hid_event_buffer, g_last_input_report,
           sizeof(g_last_input_report));
    return UX_SUCCESS;
}

/** @brief 响应主机 SET_PROTOCOL（Boot 协议 0 / Report 协议 1）。 */
static void hid_kb_set_protocol(UX_SLAVE_CLASS_HID *hid, ULONG protocol)
{
    EXAMPLE_UNUSED(hid);
    EXAMPLE_LOG_INFO(TAG, "HID protocol changed -> %s (%lu)",
                     protocol == UX_DEVICE_CLASS_HID_PROTOCOL_BOOT ? "BOOT" : "REPORT", protocol);
}

/** @brief 向主机发送单次按下 + 释放按键报告。
 *  @param hid 已激活的 HID 类实例。
 *  @param keycode USB HID Usage ID（如 0x04 对应字母 'a'）。
 */
static UINT send_key_tap(UX_SLAVE_CLASS_HID *hid, UCHAR keycode)
{
    UX_SLAVE_CLASS_HID_EVENT event;
    memset(&event, 0, sizeof(event));
    event.ux_device_class_hid_event_length = 8u;
    event.ux_device_class_hid_event_buffer[2] = keycode;
    memcpy(g_last_input_report, event.ux_device_class_hid_event_buffer,
           sizeof(g_last_input_report));

    UINT status = ux_device_class_hid_event_set(hid, &event);
    if (status != UX_SUCCESS)
    {
        return status;
    }

    /* 保持按键 40 ms 后发送全零释放报告，避免触发主机长按连发。 */
    tx_thread_sleep(example_ms_to_ticks(40u));

    memset(event.ux_device_class_hid_event_buffer, 0, 8u);
    memset(g_last_input_report, 0, sizeof(g_last_input_report));
    return ux_device_class_hid_event_set(hid, &event);
}

/** @brief 工作线程入口：初始化 USBX HID 键盘并每 2 秒循环发送 'a'..'z' 按键报告。 */
static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    static UX_SLAVE_CLASS_HID_PARAMETER hid_param = {
        .ux_slave_class_hid_instance_activate = hid_kb_activate,
        .ux_slave_class_hid_instance_deactivate = hid_kb_deactivate,
        .ux_device_class_hid_parameter_report_address = g_kb_report_desc,
        .ux_device_class_hid_parameter_report_id = UX_FALSE,
        .ux_device_class_hid_parameter_report_length = sizeof(g_kb_report_desc),
        .ux_device_class_hid_parameter_callback = hid_kb_set_report,
        .ux_device_class_hid_parameter_get_callback = hid_kb_get_report,
        .ux_device_class_hid_parameter_set_protocol_callback = hid_kb_set_protocol,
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
    EXAMPLE_LOG_INFO(TAG, "USBX HID Keyboard ready");

    UCHAR key_offset = 0u;
    ULONG sent_count = 0u;
    for (;;)
    {
        UX_SLAVE_CLASS_HID *hid = g_hid;
        if (hid != UX_NULL)
        {
            UCHAR keycode = (UCHAR)(0x04u + key_offset); /* 0x04='a' .. 0x1D='z' */
            if (send_key_tap(hid, keycode) == UX_SUCCESS)
            {
                ++sent_count;
                example_platform_heartbeat(sent_count);
                EXAMPLE_LOG_INFO(TAG, "sent key='%c' (usage=0x%02x) count=%lu led=0x%02x",
                                 (char)('a' + key_offset), (UINT)keycode, sent_count,
                                 (UINT)g_led_state);
                key_offset = (UCHAR)((key_offset + 1u) % 26u);
            }
            tx_thread_sleep(example_ms_to_ticks(1960u));
        }
        else
        {
            tx_thread_sleep(example_ms_to_ticks(100u));
        }
    }
}

UINT example_init(void)
{
    return tx_thread_create(&g_worker_thread, "hid_kb", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), UX_EX_WORKER_PRIORITY, UX_EX_CTRL_PRIORITY,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
