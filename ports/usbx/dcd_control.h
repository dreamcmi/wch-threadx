/**
 * SPDX-License-Identifier: Apache-2.0
 * @file dcd_control.h
 * @brief USBFS 和 USBHS 的 EP0 数据阶段、标准请求分派和设备控制线程。
 * @details 各 IP 处理硬件中断和清标志，控制线程在允许阻塞的上下文中调用 USBX。
 */
#ifndef WCH_DCD_CONTROL_H
#define WCH_DCD_CONTROL_H

#include "dcd_requests.h"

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
    ep0_send(length, toggle);
}

/** @brief 接收控制写数据，校验完整长度后再把请求交给 USBX。 */
static void control_out(void)
{
    UINT length = ep0_rx_length();
    UINT total = control.setup[6] | (control.setup[7] << 8);
    if (control.setup[0] & DIRECTION)
    {
        ep0_rx(length ? STALL : NAK);
        return;
    }
    if (length > CONTROL_SIZE || total > sizeof(control.data) ||
        control.received + length > total ||
        (length < CONTROL_SIZE && control.received + length != total))
    {
        ep0_rx(STALL);
        ep0_tx(STALL);
        return;
    }
    dma_fence();
    memcpy(control.data + control.received, ep0, length);
    control.received += length;
    if (control.received < total)
        ep0_next_out();
    else
    {
        ep0_rx(NAK);
        control.ready = 1;
        tx_event_flags_set(&events, SETUP_EVENT, TX_OR);
    }
}

/** @brief SETUP 已保存，控制写先收齐数据，其他请求直接交给控制线程。 */
static inline __attribute__((always_inline)) void setup_data_stage(void)
{
    UINT length = control.setup[6] | (control.setup[7] << 8);
    if (!(control.setup[0] & DIRECTION) && length)
    {
        if (length > sizeof(control.data))
        {
            ep0_tx(STALL);
            ep0_rx(STALL);
        }
        else
            ep0_rx(TOGGLE | ACK);
    }
    else
    {
        control.ready = 1;
        tx_event_flags_set(&events, SETUP_EVENT, TX_OR);
    }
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
    if (control_response_valid(setup))
    {
        if (status != UX_SUCCESS || control.stalled)
        {
            ep0_tx(STALL);
            ep0_rx(STALL);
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
            UINT now = bus_suspended();
            if (now != suspended && _ux_system_slave->ux_system_slave_change_function)
                _ux_system_slave->ux_system_slave_change_function(now ? UX_DEVICE_SUSPENDED
                                                                      : UX_DEVICE_RESUMED);
            suspended = now;
        }
    }
}

/** @brief 在初始化线程中创建控制线程并安装 DCD 命令入口，成功后才可连接设备。
 *  @param event_name 事件组名称，须在设备运行期间保持有效。
 *  @param thread_name 控制线程名称，须在设备运行期间保持有效。
 *  @return 成功返回 UX_SUCCESS，创建失败返回对应的 USBX 错误码。
 */
static inline UINT register_dcd(CHAR *event_name, CHAR *thread_name)
{
    UX_SLAVE_DCD *dcd = &_ux_system_slave->ux_system_slave_dcd;
    if (tx_event_flags_create(&events, event_name) != TX_SUCCESS)
        return UX_EVENT_ERROR;
    if (tx_thread_create(&controller, thread_name, worker, 0, worker_stack, sizeof(worker_stack), 3,
                         3, TX_NO_TIME_SLICE, TX_AUTO_START) != TX_SUCCESS)
        return UX_THREAD_ERROR;
    dcd->ux_slave_dcd_function = dispatch;
    dcd->ux_slave_dcd_controller_hardware = endpoints;
    dcd->ux_slave_dcd_status = UX_DCD_STATUS_OPERATIONAL;
    return UX_SUCCESS;
}

#endif
