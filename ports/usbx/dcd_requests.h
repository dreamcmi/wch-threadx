/**
 * SPDX-License-Identifier: Apache-2.0
 * @file dcd_requests.h
 * @brief CH32H417、CH32X315、CH32V317、CH585M 和 CH592F 共用的 USBX 设备标准请求处理。
 * @details 由 USBFS 和 USBHS 驱动在定义端点表和 dispatch() 后引入，仅在控制线程中调用。
 */
#ifndef WCH_DCD_REQUESTS_H
#define WCH_DCD_REQUESTS_H

/** @brief 处理标准接口请求。只重置被重新选择的接口，不影响同一配置的其他接口。 */
static UINT interface_request(UX_SLAVE_TRANSFER *request, UINT index, UINT value, UINT length)
{
    UX_SLAVE_DEVICE *device = &_ux_system_slave->ux_system_slave_device;
    UX_SLAVE_INTERFACE *itf = device->ux_slave_device_first_interface;
    while (itf && itf->ux_slave_interface_descriptor.bInterfaceNumber != index)
        itf = itf->ux_slave_interface_next_interface;
    if (!itf || device->ux_slave_device_state != UX_DEVICE_CONFIGURED)
        return UX_INTERFACE_HANDLE_UNKNOWN;
    if (request->ux_slave_transfer_request_setup[1] == UX_GET_STATUS)
    {
        /* USB 2.0 §9.4.5，已配置接口的两个状态字节均为零。 */
        if (value || length != 2)
            return UX_INVALID_PARAMETER;
        memset(request->ux_slave_transfer_request_data_pointer, 0, 2);
        request->ux_slave_transfer_request_phase = UX_TRANSFER_PHASE_DATA_OUT;
        return ux_device_stack_transfer_request(request, 2, 2);
    }
    if (length)
        return UX_INVALID_PARAMETER;
    if (value != itf->ux_slave_interface_descriptor.bAlternateSetting)
        return _ux_device_stack_control_request_process(request);
    /* USBX 同值时直接返回。先通知等待的调用者，再清除 HALT 并从 DATA0 开始。 */
    for (UX_SLAVE_ENDPOINT *ep = itf->ux_slave_interface_first_endpoint; ep;
         ep = ep->ux_slave_endpoint_next_endpoint)
    {
#ifdef WCH_USBX_ISO
        /* 重复选择同一个 Alt 不会重新触发类的 change 回调，保留正在运行的流。 */
        if ((ep->ux_slave_endpoint_descriptor.bmAttributes & UX_MASK_ENDPOINT_TYPE) ==
            UX_ISOCHRONOUS_ENDPOINT)
            continue;
#endif
        ux_device_stack_transfer_abort(&ep->ux_slave_endpoint_transfer_request,
                                       UX_TRANSFER_BUS_RESET);
        if (resetting || dispatch(&_ux_system_slave->ux_system_slave_dcd, UX_DCD_RESET_ENDPOINT,
                                  ep) != UX_SUCCESS)
            return UX_TRANSFER_ERROR;
        ep->ux_slave_endpoint_state = UX_ENDPOINT_RESET;
    }
    return UX_SUCCESS;
}

/** @brief 补齐 USBX v6.5.2 标准请求的边界行为。类请求和厂商请求仍由 USBX 处理。 */
static UINT standard_request(UX_SLAVE_TRANSFER *request)
{
    UX_SYSTEM_SLAVE *system = _ux_system_slave;
    UCHAR *setup = request->ux_slave_transfer_request_setup;
    UINT type = setup[0], command = setup[1];
    UINT value = _ux_utility_short_get(setup + 2);
    UINT index = _ux_utility_short_get(setup + 4);
    UINT length = _ux_utility_short_get(setup + 6);
    if ((type == UX_REQUEST_TARGET_INTERFACE && command == UX_SET_INTERFACE) ||
        (type == (UX_REQUEST_IN | UX_REQUEST_TARGET_INTERFACE) && command == UX_GET_STATUS))
        return interface_request(request, index, value, length);
#ifdef WCH_USBX_ISO
    /* 本端口按每次主机轮询交付数据，没有约定跨帧的同步事件。
     * USBX 默认只应答状态阶段，不能把当前帧号当成同步事件的帧号。 */
    if (type == (UX_REQUEST_IN | UX_REQUEST_TARGET_ENDPOINT) && command == UX_SYNCH_FRAME)
        return UX_FUNCTION_NOT_SUPPORTED;
    /* USBX 的 SET/CLEAR_FEATURE 会忽略 DCD 返回值。这里直接让 EP0 拒绝
     * 对等时端点的 HALT 操作，避免清除正在收发的端点状态。 */
    if (type == UX_REQUEST_TARGET_ENDPOINT &&
        (command == UX_SET_FEATURE || command == UX_CLEAR_FEATURE))
    {
        WCH_ENDPOINT *slot = endpoint_slot(index & ~DIRECTION, index & DIRECTION);
        if (slot && slot->endpoint && slot->iso)
            return UX_FUNCTION_NOT_SUPPORTED;
    }
#endif
    if (type == (UX_REQUEST_IN | UX_REQUEST_TARGET_ENDPOINT) && command == UX_GET_STATUS)
    {
        /* 先核对完整地址。EP0 两个方向都指向同一个控制端点。 */
        UINT number = index & ~DIRECTION;
#ifdef UX_DEVICE_BIDIRECTIONAL_ENDPOINT_SUPPORT
        WCH_ENDPOINT *slot = endpoint_slot(number, index & DIRECTION);
        if (value || length != 2 || !slot || !slot->endpoint ||
            (number && slot->in != (index & DIRECTION)))
#else
        if (value || length != 2 || number >= ENDPOINTS || !endpoints[number].endpoint ||
            (number && endpoints[number].in != (index & DIRECTION)))
#endif
            return UX_INVALID_PARAMETER;
    }
    if (type == UX_REQUEST_TARGET_DEVICE && command == UX_SET_CONFIGURATION && value &&
        value == system->ux_system_slave_device.ux_slave_device_configuration_selected)
    {
        /* USB 2.0 §9.4.5，同值配置也要复位全部端点。让 USBX 撤销类和旧请求后重建。 */
        if (index || length || ux_device_stack_configuration_set(0) != UX_SUCCESS || resetting)
            return UX_TRANSFER_ERROR;
    }
#ifdef WCH_USBX_FS
    /* USBFS 只支持全速。上游收到类型 7 时总会尝试发送全速配置。 */
    if (type == UX_REQUEST_IN && command == UX_GET_DESCRIPTOR &&
        ((value >> 8) == UX_OTHER_SPEED_DESCRIPTOR_ITEM ||
         (value >> 8) == UX_DEVICE_QUALIFIER_DESCRIPTOR_ITEM))
        return UX_FUNCTION_NOT_SUPPORTED;
#else
    if (type == UX_REQUEST_IN && command == UX_GET_DESCRIPTOR &&
        (value >> 8) == UX_OTHER_SPEED_DESCRIPTOR_ITEM &&
        system->ux_system_slave_speed == UX_FULL_SPEED_DEVICE)
    {
        /* USBX 固定从 full_speed 字段发送类型 7。只有控制线程分派请求，
         * 全速时临时借用该字段选择高速框架，返回前恢复，仍由上游裁剪长度。 */
        UCHAR *saved = system->ux_system_slave_device_framework_full_speed;
        ULONG size = system->ux_system_slave_device_framework_length_full_speed;
        system->ux_system_slave_device_framework_full_speed =
            system->ux_system_slave_device_framework_high_speed;
        system->ux_system_slave_device_framework_length_full_speed =
            system->ux_system_slave_device_framework_length_high_speed;
        UINT status = _ux_device_stack_control_request_process(request);
        system->ux_system_slave_device_framework_full_speed = saved;
        system->ux_system_slave_device_framework_length_full_speed = size;
        return status;
    }
#endif
    return _ux_device_stack_control_request_process(request);
}
#endif
