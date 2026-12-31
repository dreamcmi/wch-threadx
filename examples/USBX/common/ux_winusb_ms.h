/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ux_winusb_ms.h
 * @brief WinUSB 单接口回显和吞吐示例共用的 Microsoft OS 1.0 描述符与请求回调。
 */
#ifndef UX_WINUSB_MS_H
#define UX_WINUSB_MS_H
#include "ux_example_common.h"
#include <string.h>

enum
{
    WINUSB_VENDOR_CODE = 0x20u
};

/* Microsoft OS 1.0 Extended Compat ID Feature Descriptor (wIndex = 4) */
static const UCHAR g_ms_compat_id[40] = {40u,       0u, 0u,  0u,  0u,  1u,  4u,  0u, 1u,
                                         [16] = 0u, 1u, 'W', 'I', 'N', 'U', 'S', 'B'};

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
#ifdef WCH_USBX_ISO
    /* 等时接口和批量接口使用不同的 GUID，避免测速程序误选。 */
    .guid = u"{EB7A6411-FD42-420B-A2F2-48D630F82CAC}",
#else
    .guid = u"{F7ADB823-FFAC-4625-A5EA-28D0368F363A}",
#endif
};
_Static_assert(sizeof(g_ms_ext_props) == 142u &&
                   sizeof(g_ms_ext_props) <= UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH,
               "Microsoft OS 1.0 feature descriptor must fit EP0 control buffer");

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
#endif
