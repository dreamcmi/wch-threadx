/**
 * SPDX-License-Identifier: Apache-2.0
 * @file winusb.c
 * @brief 自定义 USBX 设备类。接口 0 使用 WinUSB，两个批量端点独立收发。
 */
#include "../example.h"
#include "config.h"
#include "device.h"
#include "ux_device_stack.h"
#include "ux_system.h"
#include <stdint.h>
#include <string.h>

static struct
{
    UX_SLAVE_TRANSFER *in;
    UX_SLAVE_TRANSFER *out;
} bulk;

/* Microsoft OS 1.0 的兼容 ID 与接口属性，分别由 wIndex 4、5 读取。 */
static const UCHAR compatible[40] = {40,       0, 0,   0,   0,   1,   4,   0,  1,
                                     [16] = 0, 1, 'W', 'I', 'N', 'U', 'S', 'B'};
static const struct
{
    UCHAR header[20];
    uint16_t property[20];
    UCHAR length[4];
    uint16_t guid[39];
} properties = {
    .header = {142, 0, 0, 0, 0, 1, 5, 0, 1, 0, 132, 0, 0, 0, 1, 0, 0, 0, 40, 0},
    .property = u"DeviceInterfaceGUID",
    .length = {78, 0, 0, 0},
    .guid = u"{F7ADB823-FFAC-4625-A5EA-28D0368F363A}",
};
_Static_assert(sizeof(properties) == 142 &&
                   sizeof(properties) <= UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH,
               "OS feature descriptor size");

/** @brief 校验微软扩展请求，允许主机先读取描述符头再索取完整内容。
 *  @param size 输入为 EP0 缓冲容量，返回实际写入长度。
 *  @return 成功返回 UX_SUCCESS，无效请求由 USBX 在控制端点上拒绝。
 */
static UINT vendor_request(ULONG request, ULONG value, ULONG index, ULONG length, UCHAR *data,
                           ULONG *size)
{
    const UX_SLAVE_ENDPOINT *ep0 =
        &_ux_system_slave->ux_system_slave_device.ux_slave_device_control_endpoint;
    UCHAR type = ep0->ux_slave_endpoint_transfer_request.ux_slave_transfer_request_setup[0];
    if (request != 0x20 || value || !length)
        return UX_INVALID_PARAMETER;

    const void *descriptor;
    ULONG bytes;
    if (index == 4 && type == 0xc0)
    {
        descriptor = compatible;
        bytes = sizeof(compatible);
    }
    else if (index == 5 && (type == 0xc1 || type == 0xc0))
    {
        descriptor = &properties;
        bytes = sizeof(properties);
    }
    else
        return UX_INVALID_PARAMETER;

    if (bytes > length)
        bytes = length;
    if (bytes > *size)
        return UX_MEMORY_INSUFFICIENT;
    memcpy(data, descriptor, bytes);
    *size = bytes;
    return UX_SUCCESS;
}

/** @brief 仅在两个端点均匹配设备描述符后才将读写请求交给应用。 */
static UINT activate(UX_SLAVE_INTERFACE *interface)
{
    UX_SLAVE_ENDPOINT *out = interface->ux_slave_interface_first_endpoint;
    UX_SLAVE_ENDPOINT *in = out ? out->ux_slave_endpoint_next_endpoint : UX_NULL;
    if (!in || out->ux_slave_endpoint_descriptor.bEndpointAddress != DATA_OUT ||
        in->ux_slave_endpoint_descriptor.bEndpointAddress != DATA_IN)
        return UX_NO_CLASS_MATCH;

    interface->ux_slave_interface_class_instance = &bulk;
    bulk.out = &out->ux_slave_endpoint_transfer_request;
    bulk.in = &in->ux_slave_endpoint_transfer_request;
    bulk.out->ux_slave_transfer_request_timeout = READ_TIMEOUT;
    usb_echo_activate();
    return UX_SUCCESS;
}

/** @brief 控制线程分派类命令。撤销配置时先使排队的回显失效，再取消在途请求。 */
static UINT class_entry(UX_SLAVE_CLASS_COMMAND *cmd)
{
    switch (cmd->ux_slave_class_command_request)
    {
    case UX_SLAVE_CLASS_COMMAND_INITIALIZE:
        cmd->ux_slave_class_command_class_ptr->ux_slave_class_instance = &bulk;
        return UX_SUCCESS;
    case UX_SLAVE_CLASS_COMMAND_QUERY:
        return cmd->ux_slave_class_command_class == 0xff ? UX_SUCCESS : UX_NO_CLASS_MATCH;
    case UX_SLAVE_CLASS_COMMAND_ACTIVATE:
        return activate(cmd->ux_slave_class_command_interface);
    case UX_SLAVE_CLASS_COMMAND_DEACTIVATE:
        if (usb_echo_deactivate())
        {
            ux_device_stack_transfer_abort(bulk.in, UX_TRANSFER_BUS_RESET);
            ux_device_stack_transfer_abort(bulk.out, UX_TRANSFER_BUS_RESET);
        }
        return UX_SUCCESS;
    case UX_SLAVE_CLASS_COMMAND_UNINITIALIZE:
        return UX_SUCCESS;
    default:
        return UX_FUNCTION_NOT_SUPPORTED;
    }
}

void usb_echo_register(void)
{
    static UCHAR name[] = "WinUSB";
    example_check(ux_device_stack_microsoft_extension_register(0x20, vendor_request));
    example_check(ux_device_stack_class_register(name, class_entry, 1, 0, UX_NULL));
}

/** @brief 主机按已知长度收发。两个长度参数相等，整包末尾不追加零长度包。 */
static UINT transfer(UX_SLAVE_TRANSFER *request, UCHAR *data, ULONG size, ULONG *actual)
{
    request->ux_slave_transfer_request_data_pointer = data;
    UINT status = ux_device_stack_transfer_request(request, size, size);
    *actual = request->ux_slave_transfer_request_actual_length;
    return status;
}

UINT usb_echo_read(UCHAR *data, ULONG capacity, ULONG *actual)
{
    return transfer(bulk.out, data, capacity, actual);
}

UINT usb_echo_write(UCHAR *data, ULONG length, ULONG *actual)
{
    return transfer(bulk.in, data, length, actual);
}
