/**
 * SPDX-License-Identifier: Apache-2.0
 * @file transport.h
 * @brief 为单向和回显测速提供同一对端点，按配置选择 USBX CDC ACM 或 WinUSB。
 */
#ifndef USBX_BENCH_TRANSPORT_H
#define USBX_BENCH_TRANSPORT_H
#include "bench_config.h"

#if !defined(WCH_USBX_H417) || !defined(WCH_USBX_HS)
#error "ThroughputBench requires H417 USBHS"
#endif

/* clang-format off */
#ifdef WCH_USBX_WINUSB
#include "ux_winusb_ms.h"
#define DEVICE_CLASS 0u
#define DEVICE_SUBCLASS 0u
#define DEVICE_REV 0x0211u
#define CONFIG_DESC(mps, interval)                                                         \
    UX_EX_CONFIG_DESC(32u, 1u, 1u, 0u, 0x80u, 50u),                                       \
    UX_EX_INTERFACE_DESC(0u, 0u, 2u, 0xffu, 0u, 0u, 0u),                                   \
    UX_EX_ENDPOINT_DESC(0x01u, UX_BULK_ENDPOINT, mps, 0u),                                  \
    UX_EX_ENDPOINT_DESC(0x82u, UX_BULK_ENDPOINT, mps, 0u)
#else
#include "ux_device_class_cdc_acm.h"
#ifdef UX_DEVICE_CLASS_CDC_ACM_WRITE_AUTO_ZLP
#error "Do not terminate fixed-size CDC blocks with a ZLP"
#endif
#define DEVICE_CLASS 2u
#define DEVICE_SUBCLASS 2u
#define DEVICE_REV 0x0210u
#define CONFIG_DESC(mps, interval)                                                         \
    UX_EX_CONFIG_DESC(75u, 2u, 1u, 0u, 0x80u, 50u),                                       \
    UX_EX_IAD_DESC(0u, 2u, 2u, 2u, 1u, 0u),                                                \
    UX_EX_INTERFACE_DESC(0u, 0u, 1u, 2u, 2u, 1u, 0u),                                      \
    UX_EX_CDC_FUNC_DESCS(0u, 1u),                                                           \
    UX_EX_ENDPOINT_DESC(0x83u, UX_INTERRUPT_ENDPOINT, 16u, interval),                       \
    UX_EX_INTERFACE_DESC(1u, 0u, 2u, 0x0au, 0u, 0u, 0u),                                   \
    UX_EX_ENDPOINT_DESC(0x01u, UX_BULK_ENDPOINT, mps, 0u),                                  \
    UX_EX_ENDPOINT_DESC(0x82u, UX_BULK_ENDPOINT, mps, 0u)
#endif
#define BENCH_FRAMEWORK(mps, interval)                                                     \
    UX_EX_DEVICE_DESC(DEVICE_CLASS, DEVICE_SUBCLASS, 0u, UX_EX_VID_WCH, 0xfe0cu,             \
                      DEVICE_REV, 1u, 2u, 3u, 1u),                                          \
    UX_EX_QUALIFIER_DESC(DEVICE_CLASS, DEVICE_SUBCLASS, 0u, 1u),                             \
    CONFIG_DESC(mps, interval)
static UCHAR full_speed[] = {BENCH_FRAMEWORK(64u, 16u)};
static UCHAR high_speed[] = {BENCH_FRAMEWORK(512u, 8u)};
static UCHAR strings[] =
    "\x09\x04\x01\x03" "WCH"
    "\x09\x04\x02\x0e" "WCH USBX Speed"
#ifdef WCH_USBX_WINUSB
    "\x09\x04\x03\x0a" "H4SPEEDW01"
    "\x00\x00\xee\x08" "MSFT100\x20";
#else
    "\x09\x04\x03\x0a" "H4SPEEDC01";
#endif
/* clang-format on */

static UX_EX_POOL_ATTR UCHAR pool[BENCH_USBX_POOL_BYTES];

static TX_SEMAPHORE connected;
static volatile UINT active;
static volatile ULONG generation;

/** @brief 先发布端点和类实例，再唤醒等待配置的应用线程。 */
static void configured(void)
{
    active = 1u;
    ux_example_state_notify(UX_DEVICE_CONFIGURED);
    (void)tx_semaphore_ceiling_put(&connected, 1u);
}

#ifdef WCH_USBX_WINUSB
static UX_SLAVE_TRANSFER *pipes[2];

/** @brief USBX 控制线程建立或撤销 WinUSB 的两个批量端点。 */
static UINT bulk_entry(UX_SLAVE_CLASS_COMMAND *command)
{
    switch (command->ux_slave_class_command_request)
    {
    case UX_SLAVE_CLASS_COMMAND_INITIALIZE:
        command->ux_slave_class_command_class_ptr->ux_slave_class_instance = pipes;
        return UX_SUCCESS;
    case UX_SLAVE_CLASS_COMMAND_QUERY:
        return command->ux_slave_class_command_class == 0xffu ? UX_SUCCESS : UX_NO_CLASS_MATCH;
    case UX_SLAVE_CLASS_COMMAND_ACTIVATE:
    {
        UX_SLAVE_INTERFACE *interface = command->ux_slave_class_command_interface;
        UX_SLAVE_ENDPOINT *out = interface->ux_slave_interface_first_endpoint;
        UX_SLAVE_ENDPOINT *in = out ? out->ux_slave_endpoint_next_endpoint : UX_NULL;
        if (!in || out->ux_slave_endpoint_descriptor.bEndpointAddress != 0x01u ||
            in->ux_slave_endpoint_descriptor.bEndpointAddress != 0x82u)
            return UX_NO_CLASS_MATCH;
        interface->ux_slave_interface_class_instance = pipes;
        pipes[0] = &out->ux_slave_endpoint_transfer_request;
        pipes[1] = &in->ux_slave_endpoint_transfer_request;
        configured();
        return UX_SUCCESS;
    }
    case UX_SLAVE_CLASS_COMMAND_DEACTIVATE:
        if (active)
        {
            active = 0u;
            ++generation;
            ux_device_stack_transfer_abort(pipes[0], UX_TRANSFER_BUS_RESET);
            ux_device_stack_transfer_abort(pipes[1], UX_TRANSFER_BUS_RESET);
        }
        return UX_SUCCESS;
    case UX_SLAVE_CLASS_COMMAND_UNINITIALIZE:
        return UX_SUCCESS;
    default:
        return UX_FUNCTION_NOT_SUPPORTED;
    }
}
#else
static UX_SLAVE_CLASS_CDC_ACM *cdc;

/** @brief CDC 激活时绑定本次配置的类实例，事务超时后可重新等待测速命令。 */
static void activate(VOID *instance)
{
    cdc = instance;
    EXAMPLE_CHECK(ux_device_class_cdc_acm_ioctl(cdc, UX_SLAVE_CLASS_CDC_ACM_IOCTL_SET_WRITE_TIMEOUT,
                                                (VOID *)(uintptr_t)BENCH_IO_TIMEOUT_TICKS));
    configured();
}

/** @brief 旧会话的在途请求由 USBX 取消，禁止向新会话续发。 */
static void deactivate(VOID *instance)
{
    EXAMPLE_UNUSED(instance);
    active = 0u;
    ++generation;
    cdc = UX_NULL;
}
#endif

/** @brief 在线程中初始化 USBX。定长数据不用空闲计时，短命令由 USB 短包结束。 */
static void start_device(void)
{
    ux_example_stack_cfg_t cfg = {.pool = pool,
                                  .pool_size = sizeof(pool),
                                  .hs_framework = high_speed,
                                  .hs_framework_len = sizeof(high_speed),
                                  .fs_framework = full_speed,
                                  .fs_framework_len = sizeof(full_speed),
                                  .string_framework = strings,
                                  .string_framework_len = sizeof(strings) - 1u};
    EXAMPLE_CHECK(ux_example_stack_start(&cfg));
#ifdef WCH_USBX_WINUSB
    static UCHAR name[] = "WinUSB";
    EXAMPLE_CHECK(
        ux_device_stack_microsoft_extension_register(WINUSB_VENDOR_CODE, winusb_vendor_request));
    EXAMPLE_CHECK(ux_device_stack_class_register(name, bulk_entry, 1u, 0u, UX_NULL));
#else
    static UX_SLAVE_CLASS_CDC_ACM_PARAMETER param = {
        .ux_slave_class_cdc_acm_instance_activate = activate,
        .ux_slave_class_cdc_acm_instance_deactivate = deactivate,
    };
    EXAMPLE_CHECK(ux_device_stack_class_register(_ux_system_slave_class_cdc_acm_name,
                                                 ux_device_class_cdc_acm_entry, 1u, 0u, &param));
#endif
    EXAMPLE_CHECK(ux_example_dcd_start(BENCH_RX_GAP_US));
}

/** @brief 阻塞收发，返回实际字节数。错误和会话失效均返回 0，不把部分数据计为成功。
 *  @param session 当前连接代号。
 *  @param send 非零为设备发送。
 *  @param buffer 独占且 4 字节对齐的 DMA 区。
 *  @param bytes 请求字节数，接收须为 512 的整数倍。
 *  @param idle 仅等待首条命令时允许永久阻塞。
 */
static ULONG transfer(ULONG session, UINT send, void *buffer, ULONG bytes, UINT idle)
{
    if (!active || session != generation)
        return 0;
    ULONG actual = 0;
    UINT status;
    ULONG timeout = idle ? UX_WAIT_FOREVER : BENCH_IO_TIMEOUT_TICKS;
#ifdef WCH_USBX_WINUSB
    UX_SLAVE_TRANSFER *req = pipes[send ? 1 : 0];
    req->ux_slave_transfer_request_data_pointer = buffer;
    req->ux_slave_transfer_request_timeout = timeout;
    status = ux_device_stack_transfer_request(req, bytes, bytes);
    actual = req->ux_slave_transfer_request_actual_length;
#else
    if (send)
        status = ux_device_class_cdc_acm_write(cdc, buffer, bytes, &actual);
    else
    {
        status = ux_device_class_cdc_acm_ioctl(cdc, UX_SLAVE_CLASS_CDC_ACM_IOCTL_SET_READ_TIMEOUT,
                                               (VOID *)(uintptr_t)timeout);
        if (status == UX_SUCCESS)
            status = ux_device_class_cdc_acm_read(cdc, buffer, bytes, &actual);
    }
#endif
    return status == UX_SUCCESS && active && session == generation ? actual : 0u;
}
#endif
