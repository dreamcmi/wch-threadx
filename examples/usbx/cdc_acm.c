/**
 * SPDX-License-Identifier: Apache-2.0
 * @file cdc_acm.c
 * @brief 用 USBX 官方 CDC ACM 类实现虚拟串口的同步读写。
 */
#include "../example.h"
#include "config.h"
#include "device.h"
#include "ux_device_class_cdc_acm.h"
#include "ux_device_stack.h"

static UX_SLAVE_CLASS_CDC_ACM *serial;

/** @brief 先设置同步读超时，再通知应用可以使用串口。 */
static void activate(VOID *instance)
{
    example_check(ux_device_class_cdc_acm_ioctl(
        instance, UX_SLAVE_CLASS_CDC_ACM_IOCTL_SET_READ_TIMEOUT, (VOID *)READ_TIMEOUT));
    serial = instance;
    usb_echo_activate();
}

/** @brief CDC 类已撤销在途传输，这里只清除连接状态和实例指针。 */
static void deactivate(VOID *instance)
{
    (void)instance;
    usb_echo_deactivate();
    serial = UX_NULL;
}

void usb_echo_register(void)
{
    static UX_SLAVE_CLASS_CDC_ACM_PARAMETER parameters = {activate, deactivate, UX_NULL};
    example_check(ux_device_stack_class_register(_ux_system_slave_class_cdc_acm_name,
                                                 ux_device_class_cdc_acm_entry, 1, 0, &parameters));
}

UINT usb_echo_read(UCHAR *data, ULONG capacity, ULONG *actual)
{
    return ux_device_class_cdc_acm_read(serial, data, capacity, actual);
}

UINT usb_echo_write(UCHAR *data, ULONG length, ULONG *actual)
{
    return ux_device_class_cdc_acm_write(serial, data, length, actual);
}
