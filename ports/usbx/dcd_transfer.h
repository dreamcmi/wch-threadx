/**
 * SPDX-License-Identifier: Apache-2.0
 * @file dcd_transfer.h
 * @brief USBFS 与 USBHS 共用的同步传输、取消、端点状态切换和 USBX 命令分派。
 * @details 控制器先提供端点操作，再引入本文件。线程和中断共用同一份端点表。
 */
#ifndef WCH_DCD_TRANSFER_H
#define WCH_DCD_TRANSFER_H

/* 独立 USBD 和 CH56x RAMX 驱动目前仅实现控制端点及等时端点。 */
#if defined(WCH_USBX_CH569) || defined(WCH_USBX_USBD)
#define WCH_USBX_ISO_ONLY
#endif

/** @brief USBX 自己通知被取消的线程，DCD 不得再释放一次信号量。 */
static void cancel(WCH_ENDPOINT *slot)
{
#ifdef WCH_USBX_ISO
    if (slot->iso)
    {
        /* 等时 IN 空闲时回零长包，OUT 等新请求到达再开放 DMA。 */
        if (!resetting && iso_pause(slot) && !bus_reset_pending())
            iso_begin(slot, UX_NULL);
    }
#endif
#ifndef WCH_USBX_ISO_ONLY
#ifdef WCH_USBX_ISO
    else
#endif
        (void)pause_endpoint(slot);
#endif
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
#ifdef WCH_USBFS_DMA_WINDOW
        (length && !fs_dma_valid(request->ux_slave_transfer_request_data_pointer, length)) ||
#endif
#ifdef WCH_USBX_ISO
        /* 一次请求对应一个服务周期。IN 允许空包，OUT 必须容纳一个完整包。
         * 禁止 USBX 在整包之后追加一个占用下个周期的结束包。 */
        (slot->iso &&
         (length > slot->packet_size || request->ux_slave_transfer_request_force_zlp)) ||
#endif
        ((uintptr_t)request->ux_slave_transfer_request_data_pointer & 3u) ||
        (!slot->in && (!length || length % slot->packet_size)))
    {
        request->ux_slave_transfer_request_status = UX_TRANSFER_STATUS_ABORT;
        return UX_INVALID_PARAMETER;
    }

    TX_INTERRUPT_SAVE_AREA
    TX_DISABLE
    if (resetting || slot->endpoint != ep || slot->active ||
#ifdef WCH_USBHS_TX_AF
        !select_tx(slot) ||
#endif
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
#ifdef WCH_USBX_ISO
    if (slot->iso)
    {
        if (!iso_pause(slot) || bus_reset_pending())
        {
            request->ux_slave_transfer_request_status = UX_TRANSFER_STATUS_ABORT;
            TX_RESTORE
            return UX_TRANSFER_BUS_RESET;
        }
        iso_begin(slot, request);
    }
#endif
#ifndef WCH_USBX_ISO_ONLY
#ifdef WCH_USBX_ISO
    else
#endif
        begin_transfer(slot, request);
#endif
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
#ifdef WCH_USBX_HS
    case UX_DCD_GET_FRAME_NUMBER:
        *(ULONG *)arg = HS_FRAME_NUMBER();
        return UX_SUCCESS;
#endif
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
#ifdef UX_DEVICE_BIDIRECTIONAL_ENDPOINT_SUPPORT
        UINT address = (uintptr_t)arg;
        WCH_ENDPOINT *slot = endpoint_slot(address & 0x7f, address & DIRECTION);
        if (!slot || !slot->endpoint)
            return UX_ERROR;
        return slot->endpoint->ux_slave_endpoint_state == UX_ENDPOINT_HALTED;
#else
        UINT number = (uintptr_t)arg & 0x7f;
        if (number >= ENDPOINTS || !endpoints[number].endpoint)
            return UX_ERROR;
        return endpoints[number].endpoint->ux_slave_endpoint_state == UX_ENDPOINT_HALTED;
#endif
    }
    case UX_DCD_DESTROY_ENDPOINT:
    case UX_DCD_STALL_ENDPOINT:
    case UX_DCD_RESET_ENDPOINT:
    {
        WCH_ENDPOINT *slot = ep->ux_slave_endpoint_ed;
        if (!slot)
            return UX_ENDPOINT_HANDLE_UNKNOWN;
#ifdef WCH_USBX_ISO
        /* 等时端点没有 HALT 状态，也不使用数据翻转位。 */
        if (slot->iso && command != UX_DCD_DESTROY_ENDPOINT)
            return command == UX_DCD_RESET_ENDPOINT ? UX_SUCCESS : UX_FUNCTION_NOT_SUPPORTED;
#endif
        TX_INTERRUPT_SAVE_AREA
        TX_DISABLE
        if (slot == endpoints)
            control.stalled = command == UX_DCD_STALL_ENDPOINT;
#ifndef WCH_USBX_ISO_ONLY
        else if (command != UX_DCD_DESTROY_ENDPOINT)
        {
#ifdef WCH_USBHS_TX_AF
            /* 清除未选中地址的 HALT 时，只清软件 PID，不能中断另一地址的 DMA。 */
            if (!select_tx(slot))
            {
                if (command == UX_DCD_RESET_ENDPOINT)
                    slot->toggle = 0;
                TX_RESTORE
                return command == UX_DCD_RESET_ENDPOINT ? UX_SUCCESS : UX_TRANSFER_NOT_READY;
            }
#endif
            /* HALT 和清 HALT 都可能碰到已发出 ACK 的事务。先停 DMA 再改
             * PID，防止迟到的中断重新开放 STALL 或使数据错位。 */
            if (pause_endpoint(slot))
                complete(slot, slot->active);
#ifdef WCH_USBHS_BURST
            else if (!resetting && slot->in && slot->burst && slot->active)
            {
                /* 突发发送中途不能可靠地读出字节进度，禁止从段首重放。 */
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
                *slot->response = response_bits(slot, STALL);
            }
            else
            {
                slot->toggle = 0;
                if (slot->active)
                {
                    arm_packet(slot, slot->active);
#ifdef WCH_USBFS_RX_GAP
                    if (slot->active->ux_slave_transfer_request_actual_length)
                        gap_restart(slot, slot->active);
#endif
                }
                else
                    *slot->response = response_bits(slot, NAK);
            }
        }
#endif
        if (command == UX_DCD_DESTROY_ENDPOINT)
        {
            if (slot != endpoints)
            {
                /* USBX 通过 DCD 的取消路径停妥 DMA，并唤醒仍阻塞在该请求上的线程。
                 * 此时端点映射必须有效，不能提前清空 active 或释放硬件。 */
                if (slot->active)
                    ux_device_stack_transfer_abort(slot->active, UX_TRANSFER_BUS_RESET);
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

#endif
