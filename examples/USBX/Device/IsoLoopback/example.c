/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief USBX 等时回显。主机在接口 0 选择 Alt 1 后，每毫秒收发一包。
 */
#include "ux_example_common.h"
#include "ux_winusb_ms.h"

enum
{
    EP_OUT = 0x02u,
    EP_IN = 0x81u,
    PACKET_SIZE = 64u,
    PACKET_COUNT = 4u,
    START_RX = 1u,
    START_TX = 2u
};

/* Alt 0 不占用周期带宽。Alt 1 的两个同步数据端点均按总线帧计时。
 * bInterval 以 2^(n-1) 个帧或微帧计，全速取 1，高速取 4。 */
/* clang-format off */
#define ISO_DEVICE                                                                                  \
    UX_EX_DEVICE_DESC(0u, 0u, 0u, UX_EX_VID_WCH, 0xFE32u, 0x0100u, 1u, 2u, 3u, 1u)
#define ISO_CONFIG(interval)                                                                        \
    UX_EX_CONFIG_DESC(41u, 1u, 1u, 0u, 0x80u, 50u),                                               \
    UX_EX_INTERFACE_DESC(0u, 0u, 0u, 0xFFu, 0u, 0u, 0u),                                          \
    UX_EX_INTERFACE_DESC(0u, 1u, 2u, 0xFFu, 0u, 0u, 0u),                                          \
    UX_EX_ENDPOINT_DESC(EP_OUT, 0x0Du, PACKET_SIZE, interval),                                     \
    UX_EX_ENDPOINT_DESC(EP_IN, 0x0Du, PACKET_SIZE, interval)

static UCHAR fs_framework[] = {
    ISO_DEVICE,
#ifdef WCH_USBX_HS
    UX_EX_QUALIFIER_DESC(0u, 0u, 0u, 1u),
#endif
    ISO_CONFIG(1u),
};
#ifdef WCH_USBX_HS
static UCHAR hs_framework[] = {
    ISO_DEVICE, UX_EX_QUALIFIER_DESC(0u, 0u, 0u, 1u), ISO_CONFIG(4u),
};
#endif
static UCHAR strings[] =
    "\x09\x04\x01\x03" "WCH"
    "\x09\x04\x02\x15" "WCH USBX ISO Loopback"
    "\x09\x04\x03\x09" "WCHISO001"
    "\x00\x00\xee\x08" "MSFT100\x20";
/* clang-format on */

#if defined(WCH_RAM_KB) && WCH_RAM_KB <= 12
static UX_EX_POOL_ATTR UCHAR pool[1792];
#else
static UX_EX_POOL_ATTR UCHAR pool[4096];
#endif
static UX_EX_DMA_ALIGN UCHAR rx_data[PACKET_SIZE];
static UX_EX_DMA_ALIGN UCHAR tx_data[PACKET_SIZE];
static TX_EVENT_FLAGS_GROUP events;
static TX_THREAD rx_thread, tx_thread;
static EXAMPLE_STACK_ALIGN UCHAR rx_stack[UX_EX_STACK_MEDIUM], tx_stack[UX_EX_STACK_SMALL];

/* 仅两个工作线程和控制线程访问队列。工作线程的抢占阈值与控制线程优先级
 * 相同，取包、复制、提交之间不会切换接口。阻塞期间由 session 识别旧请求。 */
static struct
{
    UX_SLAVE_TRANSFER *out, *in;
    ULONG session;
    UINT head, count;
    struct
    {
        ULONG length;
        UCHAR data[PACKET_SIZE];
    } packet[PACKET_COUNT];
    volatile ULONG received, echoed, dropped, errors;
} stream;

/** @brief 控制线程在旧端点销毁后切换队列，禁止跨 Alt 回显旧数据。 */
static UINT select_stream(UX_SLAVE_INTERFACE *itf)
{
    ++stream.session;
    stream.out = stream.in = UX_NULL;
    stream.head = stream.count = 0u;
    if (!itf || !itf->ux_slave_interface_descriptor.bAlternateSetting)
        return UX_SUCCESS;

    UX_SLAVE_ENDPOINT *out = itf->ux_slave_interface_first_endpoint;
    UX_SLAVE_ENDPOINT *in = out ? out->ux_slave_endpoint_next_endpoint : UX_NULL;
    if (!in || out->ux_slave_endpoint_descriptor.bEndpointAddress != EP_OUT ||
        in->ux_slave_endpoint_descriptor.bEndpointAddress != EP_IN)
        return UX_NO_CLASS_MATCH;
    stream.out = &out->ux_slave_endpoint_transfer_request;
    stream.in = &in->ux_slave_endpoint_transfer_request;
    stream.out->ux_slave_transfer_request_data_pointer = rx_data;
    stream.in->ux_slave_transfer_request_data_pointer = tx_data;
    tx_event_flags_set(&events, START_RX | START_TX, TX_OR);
    return UX_SUCCESS;
}

/** @brief USBX 自定义类入口。配置时只发布空闲接口，SET_INTERFACE 才开流。 */
static UINT iso_entry(UX_SLAVE_CLASS_COMMAND *cmd)
{
    UX_SLAVE_INTERFACE *itf;
    switch (cmd->ux_slave_class_command_request)
    {
    case UX_SLAVE_CLASS_COMMAND_INITIALIZE:
        cmd->ux_slave_class_command_class_ptr->ux_slave_class_instance = &stream;
        return UX_SUCCESS;
    case UX_SLAVE_CLASS_COMMAND_QUERY:
        return cmd->ux_slave_class_command_class == 0xFFu ? UX_SUCCESS : UX_NO_CLASS_MATCH;
    case UX_SLAVE_CLASS_COMMAND_ACTIVATE:
        itf = cmd->ux_slave_class_command_interface;
        itf->ux_slave_interface_class_instance = &stream;
        ux_example_state_notify(UX_DEVICE_CONFIGURED);
        return select_stream(itf);
    case UX_SLAVE_CLASS_COMMAND_CHANGE:
        return select_stream(cmd->ux_slave_class_command_interface);
    case UX_SLAVE_CLASS_COMMAND_DEACTIVATE:
    case UX_SLAVE_CLASS_COMMAND_UNINITIALIZE:
        return select_stream(UX_NULL);
    default:
        return UX_FUNCTION_NOT_SUPPORTED;
    }
}

/** @brief 等待接口开流，接收成功后按实际长度入队。主机暂停读时丢弃最旧的包。 */
static void receive_entry(ULONG input)
{
    EXAMPLE_UNUSED(input);
    static UCHAR name[] = "ISO Loopback";
    const ux_example_stack_cfg_t cfg = {
        .pool = pool,
        .pool_size = sizeof(pool),
        .fs_framework = fs_framework,
        .fs_framework_len = sizeof(fs_framework),
#ifdef WCH_USBX_HS
        .hs_framework = hs_framework,
        .hs_framework_len = sizeof(hs_framework),
#endif
        .string_framework = strings,
        .string_framework_len = sizeof(strings) - 1u,
    };
    EXAMPLE_CHECK(ux_example_stack_start(&cfg));
    EXAMPLE_CHECK(
        ux_device_stack_microsoft_extension_register(WINUSB_VENDOR_CODE, winusb_vendor_request));
    EXAMPLE_CHECK(ux_device_stack_class_register(name, iso_entry, 1u, 0u, UX_NULL));
    EXAMPLE_CHECK(ux_example_dcd_start(0u));

    for (;;)
    {
        ULONG flags;
        while (!stream.out)
            EXAMPLE_CHECK(
                tx_event_flags_get(&events, START_RX, TX_OR_CLEAR, &flags, TX_WAIT_FOREVER));
        ULONG session = stream.session;
        UINT status = ux_device_stack_transfer_request(stream.out, PACKET_SIZE, PACKET_SIZE);
        if (session != stream.session)
            continue;
        if (status != UX_SUCCESS ||
            stream.out->ux_slave_transfer_request_actual_length > PACKET_SIZE)
        {
            ++stream.errors;
            tx_thread_sleep(1u);
            continue;
        }
        if (stream.count == PACKET_COUNT)
        {
            stream.head = (stream.head + 1u) % PACKET_COUNT;
            --stream.count;
            ++stream.dropped;
        }
        UINT index = (stream.head + stream.count) % PACKET_COUNT;
        ULONG length = stream.out->ux_slave_transfer_request_actual_length;
        stream.packet[index].length = length;
        memcpy(stream.packet[index].data, rx_data, length);
        ++stream.count;
        ++stream.received;
    }
}

/** @brief 按 IN 轮询周期提交一包。队列为空时发送零长包，不重放上一帧。 */
static void transmit_entry(ULONG input)
{
    EXAMPLE_UNUSED(input);
    for (;;)
    {
        ULONG flags;
        while (!stream.in)
            EXAMPLE_CHECK(
                tx_event_flags_get(&events, START_TX, TX_OR_CLEAR, &flags, TX_WAIT_FOREVER));
        ULONG session = stream.session;
        ULONG length = 0u;
        UINT echo = stream.count != 0u;
        if (echo)
        {
            length = stream.packet[stream.head].length;
            memcpy(tx_data, stream.packet[stream.head].data, length);
            stream.head = (stream.head + 1u) % PACKET_COUNT;
            --stream.count;
        }
        UINT status = ux_device_stack_transfer_request(stream.in, length, length);
        if (session != stream.session)
            continue;
        if (status != UX_SUCCESS || stream.in->ux_slave_transfer_request_actual_length != length)
        {
            ++stream.errors;
            tx_thread_sleep(1u);
        }
        else if (echo)
            example_platform_heartbeat(++stream.echoed);
    }
}

/** @brief 创建相互独立的 ISO 收发线程。 */
UINT example_init(void)
{
    UINT status = tx_event_flags_create(&events, "iso_alt");
    if (status != TX_SUCCESS)
        return status;
    status =
        tx_thread_create(&rx_thread, "iso_out", receive_entry, 0u, rx_stack, sizeof(rx_stack),
                         UX_EX_RX_PRIORITY, UX_EX_CTRL_PRIORITY, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (status != TX_SUCCESS)
        return status;
    return tx_thread_create(&tx_thread, "iso_in", transmit_entry, 0u, tx_stack, sizeof(tx_stack),
                            UX_EX_TX_PRIORITY, UX_EX_CTRL_PRIORITY, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
