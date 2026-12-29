/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ux_dcd_wch_common.h
 * @brief 两种 USBHS 控制器共用的同步传输、USBX 命令和控制线程。由对应 DCD 在硬件操作之后引入。
 */
#ifndef UX_DCD_WCH_COMMON_H
#define UX_DCD_WCH_COMMON_H

/** @brief USBX 自己通知被取消的线程，DCD 不得再释放一次信号量。 */
static void cancel(WCH_ENDPOINT *slot)
{
    (void)pause_endpoint(slot);
    slot->active = UX_NULL;
}

/** @brief 从线程提交同步请求。数据端点阻塞到完成、取消或超时，EP0 由控制线程应答。
 *  @param request 由 USBX 持有的传输对象，数据缓冲按字对齐，OUT 容量按最大包长取整。
 *  @return USBX 完成码。超时也保留已确认的实际长度。
 */
static UINT transfer(UX_SLAVE_TRANSFER *request)
{
    UX_SLAVE_ENDPOINT *ep = request->ux_slave_transfer_request_endpoint;
    WCH_ENDPOINT *slot = ep->ux_slave_endpoint_ed;
    ULONG length = request->ux_slave_transfer_request_requested_length;
    if (!slot)
    {
        request->ux_slave_transfer_request_status = UX_TRANSFER_STATUS_ABORT;
        return UX_TRANSFER_NOT_READY;
    }
    if (slot == endpoints)
    {
        /* 控制请求线程返回后才开放 EP0。USBX 的 DATA_OUT 表示设备发往主机。 */
        if (length > UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH ||
            length > _ux_utility_short_get(request->ux_slave_transfer_request_setup + 6))
            return UX_TRANSFER_BUFFER_OVERFLOW;
        control.remaining = length;
        control.zlp = request->ux_slave_transfer_request_force_zlp;
        return UX_SUCCESS;
    }
    if ((length && !request->ux_slave_transfer_request_data_pointer) ||
        ((uintptr_t)request->ux_slave_transfer_request_data_pointer & 3u) ||
        (!slot->in && (!length || length % slot->packet_size)))
    {
        request->ux_slave_transfer_request_status = UX_TRANSFER_STATUS_ABORT;
        return UX_INVALID_PARAMETER;
    }

    TX_INTERRUPT_SAVE_AREA
    TX_DISABLE
    if (resetting || slot->endpoint != ep || slot->active ||
        request->ux_slave_transfer_request_status != UX_TRANSFER_STATUS_PENDING)
    {
        if (!slot->active)
            request->ux_slave_transfer_request_status = UX_TRANSFER_STATUS_ABORT;
        TX_RESTORE
        return UX_TRANSFER_NOT_READY;
    }
    /* 上一个请求可能在进入 DCD 等待前被 USBX 取消。不能让它的计数
     * 唤醒本次传输并提前把 DMA 缓冲交还调用者。 */
    if (request->ux_slave_transfer_request_semaphore.tx_semaphore_count)
        (void)tx_semaphore_get(&request->ux_slave_transfer_request_semaphore, TX_NO_WAIT);
    slot->active = request;
#ifdef WCH_USBX_H417
    slot->bad_length = 0;
    slot->gap_us = slot == &endpoints[1] && !slot->in ? rx_gap_us : 0;
#endif
    arm_packet(slot, request);
    TX_RESTORE
    if (tx_semaphore_get(&request->ux_slave_transfer_request_semaphore,
                         request->ux_slave_transfer_request_timeout) != TX_SUCCESS)
    {
        TX_DISABLE
        if (slot->active == request)
        {
            cancel(slot);
            request->ux_slave_transfer_request_completion_code =
                resetting ? UX_TRANSFER_BUS_RESET : UX_TRANSFER_TIMEOUT;
            request->ux_slave_transfer_request_status = UX_TRANSFER_STATUS_ABORT;
        }
        else
            (void)tx_semaphore_get(&request->ux_slave_transfer_request_semaphore, TX_NO_WAIT);
        TX_RESTORE
    }
    return request->ux_slave_transfer_request_completion_code;
}

/** @brief 同步处理 USBX 设备栈命令。地址必须等 SET_ADDRESS 状态包发送完才写入。 */
static UINT dispatch(UX_SLAVE_DCD *dcd, UINT command, VOID *arg)
{
    (void)dcd;
    UX_SLAVE_ENDPOINT *ep = arg;
    switch (command)
    {
    case UX_DCD_CREATE_ENDPOINT:
        return create_endpoint(ep);
    case UX_DCD_TRANSFER_REQUEST:
        return transfer(arg);
    case UX_DCD_TRANSFER_ABORT:
        ep = ((UX_SLAVE_TRANSFER *)arg)->ux_slave_transfer_request_endpoint;
        if (ep->ux_slave_endpoint_ed && ((WCH_ENDPOINT *)ep->ux_slave_endpoint_ed)->active == arg)
            cancel(ep->ux_slave_endpoint_ed);
        return UX_SUCCESS;
    case UX_DCD_SET_DEVICE_ADDRESS:
        control.address = (uintptr_t)arg | 0x80;
        return UX_SUCCESS;
    case UX_DCD_GET_FRAME_NUMBER:
        *(ULONG *)arg = USBHSD->FRAME_NO & FRAME_MASK;
        return UX_SUCCESS;
    case UX_DCD_CHANGE_STATE:
        /* SET_CONFIGURATION(0) 只撤销配置。已配置事件仍由各类的激活回调发布。 */
        if ((uintptr_t)arg == UX_DEVICE_ATTACHED &&
            _ux_system_slave->ux_system_slave_change_function)
            _ux_system_slave->ux_system_slave_change_function(UX_DEVICE_ATTACHED);
        return (uintptr_t)arg == UX_DEVICE_ATTACHED || (uintptr_t)arg == UX_DEVICE_CONFIGURED
                   ? UX_SUCCESS
                   : UX_FUNCTION_NOT_SUPPORTED;
    case UX_DCD_ENDPOINT_STATUS:
    {
        UINT number = (uintptr_t)arg & 0x7f;
        if (number >= ENDPOINTS || !endpoints[number].endpoint)
            return UX_ERROR;
        return endpoints[number].endpoint->ux_slave_endpoint_state == UX_ENDPOINT_HALTED;
    }
    case UX_DCD_DESTROY_ENDPOINT:
    case UX_DCD_STALL_ENDPOINT:
    case UX_DCD_RESET_ENDPOINT:
    {
        WCH_ENDPOINT *slot = ep->ux_slave_endpoint_ed;
        if (!slot)
            return UX_ENDPOINT_HANDLE_UNKNOWN;
        TX_INTERRUPT_SAVE_AREA
        TX_DISABLE
        if (slot == endpoints)
            control.stalled = command == UX_DCD_STALL_ENDPOINT;
        else if (command != UX_DCD_DESTROY_ENDPOINT)
        {
            /* HALT 和清 HALT 都可能碰到已发出 ACK 的事务。先停 DMA 再改
             * PID，防止迟到的中断重新开放 STALL 或使数据错位。 */
            if (pause_endpoint(slot))
                complete(slot, slot->active);
#ifdef WCH_USBX_H417
            else if (!resetting && slot->in && slot->burst && slot->active)
            {
                /* H417 在突发发送中途不能可靠地读出字节进度，禁止从段首重放。 */
                ux_device_stack_transfer_abort(slot->active, UX_TRANSFER_ERROR);
            }
#endif
            if (resetting)
            {
                TX_RESTORE
                return UX_TRANSFER_BUS_RESET;
            }
            if (command == UX_DCD_STALL_ENDPOINT)
            {
                ep->ux_slave_endpoint_state = UX_ENDPOINT_HALTED;
                *slot->response = STALL;
            }
            else
            {
                slot->toggle = 0;
                if (slot->active)
                    arm_packet(slot, slot->active);
                else
                    *slot->response = NAK;
            }
        }
        if (command == UX_DCD_DESTROY_ENDPOINT)
        {
            if (slot != endpoints)
            {
                disable_endpoint(slot);
            }
            slot->endpoint = UX_NULL;
            ep->ux_slave_endpoint_ed = UX_NULL;
        }
        TX_RESTORE
        return UX_SUCCESS;
    }
    default:
        return UX_FUNCTION_NOT_SUPPORTED;
    }
}

/** @brief 收到首个 SETUP 后依据实际协商速率选择框架，初始化 USBX 的控制端点。 */
static void attach(void)
{
    UX_SYSTEM_SLAVE *system = _ux_system_slave;
    UX_SLAVE_DEVICE *device = &system->ux_system_slave_device;
    UX_SLAVE_ENDPOINT *ep = &device->ux_slave_device_control_endpoint;
    UX_SLAVE_TRANSFER *request = &ep->ux_slave_endpoint_transfer_request;
    if (high_speed_active())
    {
        system->ux_system_slave_speed = UX_HIGH_SPEED_DEVICE;
        system->ux_system_slave_device_framework =
            system->ux_system_slave_device_framework_high_speed;
        system->ux_system_slave_device_framework_length =
            system->ux_system_slave_device_framework_length_high_speed;
    }
    else
    {
        system->ux_system_slave_speed = UX_FULL_SPEED_DEVICE;
        system->ux_system_slave_device_framework =
            system->ux_system_slave_device_framework_full_speed;
        system->ux_system_slave_device_framework_length =
            system->ux_system_slave_device_framework_length_full_speed;
    }
    _ux_utility_descriptor_parse(
        system->ux_system_slave_device_framework, _ux_system_device_descriptor_structure,
        UX_DEVICE_DESCRIPTOR_ENTRIES, (UCHAR *)&device->ux_slave_device_descriptor);
    ep->ux_slave_endpoint_descriptor.wMaxPacketSize = CONTROL_SIZE;
    ep->ux_slave_endpoint_state = UX_ENDPOINT_RESET;
    request->ux_slave_transfer_request_endpoint = ep;
    request->ux_slave_transfer_request_timeout = UX_MS_TO_TICK(UX_CONTROL_TRANSFER_TIMEOUT);
    (void)create_endpoint(ep);
    device->ux_slave_device_state = UX_DEVICE_ATTACHED;
}

/** @brief EP0 共用 64 字节 DMA 区。载入控制读的下一段或控制写的状态零包。 */
static void control_in(UCHAR toggle)
{
    UX_SLAVE_TRANSFER *request = &endpoints[0].endpoint->ux_slave_endpoint_transfer_request;
    UINT length = control.remaining > CONTROL_SIZE ? CONTROL_SIZE : control.remaining;
    if (length)
        memcpy(ep0, request->ux_slave_transfer_request_data_pointer + control.offset, length);
    else
        control.zlp = 0;
    control.offset += length;
    control.remaining -= length;
    USBHSD->UEP0_TX_LEN = length;
    dma_fence();
    USBHSD->UEP0_TX_CTRL = toggle | ACK;
}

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
    if (type == (UX_REQUEST_IN | UX_REQUEST_TARGET_ENDPOINT) && command == UX_GET_STATUS)
    {
        /* 上游按端点号查询前先核对完整地址。只有 EP0 可共用两个方向。 */
        UINT number = index & ~DIRECTION;
        if (value || length != 2 || number >= ENDPOINTS || !endpoints[number].endpoint ||
            (number && endpoints[number].in != (index & DIRECTION)))
            return UX_INVALID_PARAMETER;
    }
    if (type == UX_REQUEST_TARGET_DEVICE && command == UX_SET_CONFIGURATION && value &&
        value == system->ux_system_slave_device.ux_slave_device_configuration_selected)
    {
        /* USB 2.0 §9.4.5，同值配置也要复位全部端点。让 USBX 撤销类和旧请求后重建。 */
        if (index || length || ux_device_stack_configuration_set(0) != UX_SUCCESS || resetting)
            return UX_TRANSFER_ERROR;
    }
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
    return _ux_device_stack_control_request_process(request);
}

/** @brief 协议栈分派 SETUP 时允许中断，新复位或新 SETUP 到达后放弃旧响应。 */
static void process_setup(void)
{
    UX_SLAVE_DEVICE *device = &_ux_system_slave->ux_system_slave_device;
    UX_SLAVE_ENDPOINT *ep = &device->ux_slave_device_control_endpoint;
    UX_SLAVE_TRANSFER *request = &ep->ux_slave_endpoint_transfer_request;
    TX_INTERRUPT_SAVE_AREA
    TX_DISABLE
    if (!control.ready || resetting)
    {
        TX_RESTORE
        return;
    }
    control.ready = 0;
    ULONG setup = setup_count;
    memcpy(request->ux_slave_transfer_request_setup, control.setup, sizeof(control.setup));
    if (control.received)
        memcpy(request->ux_slave_transfer_request_data_pointer, control.data, control.received);
    request->ux_slave_transfer_request_actual_length = control.received;
    TX_RESTORE

    if (device->ux_slave_device_state == UX_DEVICE_RESET)
        attach();
    control.offset = control.remaining = control.stalled = control.address = control.zlp = 0;
    ep->ux_slave_endpoint_state = UX_ENDPOINT_RESET;
    request->ux_slave_transfer_request_completion_code = UX_SUCCESS;
    request->ux_slave_transfer_request_phase = UX_TRANSFER_PHASE_SETUP;
    UINT status = standard_request(request);
    TX_DISABLE
    if (!resetting && setup == setup_count && !control_interrupted())
    {
        if (status != UX_SUCCESS || control.stalled)
        {
            USBHSD->UEP0_TX_CTRL = STALL;
            USBHSD->UEP0_RX_CTRL = STALL;
        }
        else
            control_in(TOGGLE);
    }
    TX_RESTORE
}

/** @brief 复位时让 USBX 先撤销旧类实例、终止请求，再接收新配置。 */
static void worker(ULONG input)
{
    (void)input;
    UINT suspended = 0;
    for (;;)
    {
        ULONG pending;
        tx_event_flags_get(&events, RESET_EVENT | SETUP_EVENT | POWER_EVENT, TX_OR_CLEAR, &pending,
                           TX_WAIT_FOREVER);
        if (pending & RESET_EVENT)
        {
            suspended = 0;
            ULONG epoch = bus_resets;
            if (_ux_system_slave->ux_system_slave_device.ux_slave_device_state != UX_DEVICE_RESET)
                ux_device_stack_disconnect();
            if (resetting == SIE_RECOVERY)
            {
                /* 让主机识别断开，等待期间允许其他线程运行。丢弃旧的 SETUP。 */
                tx_thread_sleep(UX_MS_TO_TICK(600));
                connect_device();
                continue;
            }
            TX_INTERRUPT_SAVE_AREA
            TX_DISABLE
            if (epoch == bus_resets)
                resetting = 0;
            TX_RESTORE
        }
        if (pending & SETUP_EVENT)
            process_setup();
        /* 在线程内按最新总线状态通知应用，复位时丢弃上一连接的挂起事件。 */
        if ((pending & (POWER_EVENT | RESET_EVENT)) == POWER_EVENT && !resetting &&
            _ux_system_slave->ux_system_slave_device.ux_slave_device_state == UX_DEVICE_CONFIGURED)
        {
#ifdef WCH_USBX_H417
            UINT now = !!(USBHSD->MIS_ST & USBHS_UDMS_SUSPEND);
#else
            UINT now = !!(USBHSD->MIS_ST & USBHS_UMS_SUSPEND);
#endif
            if (now != suspended && _ux_system_slave->ux_system_slave_change_function)
                _ux_system_slave->ux_system_slave_change_function(now ? UX_DEVICE_SUSPENDED
                                                                      : UX_DEVICE_RESUMED);
            suspended = now;
        }
    }
}

#endif
