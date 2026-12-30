/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief H417 USBHS 七路 CDC ACM，每路只在主机置 DTR 时原样回显。
 */
#include "ux_example_common.h"
#include "ux_device_class_cdc_acm.h"
#include "ux_device_stack.h"

enum
{
    PORT_COUNT = 7u,
    CONFIG_LENGTH = 9u + 66u * PORT_COUNT,
    FS_PACKET = 64u,
    HS_PACKET = 512u
};

/* clang-format off */
/* n 从 1 开始。控制请求走 EP0，批量收发用 EPn，通知 IN 用 EP(n+8)。 */
#define CDC_PORT(n, mps, interval)                                                           \
    UX_EX_IAD_DESC(2u * (n) - 2u, 2u, 2u, 2u, 1u, 3u + (n)),                                \
    UX_EX_INTERFACE_DESC(2u * (n) - 2u, 0u, 1u, 2u, 2u, 1u, 3u + (n)),                      \
    UX_EX_CDC_FUNC_DESCS(2u * (n) - 2u, 2u * (n) - 1u),                                     \
    UX_EX_ENDPOINT_DESC(0x88u + (n), UX_INTERRUPT_ENDPOINT, 16u, (interval)),               \
    UX_EX_INTERFACE_DESC(2u * (n) - 1u, 0u, 2u, 0x0au, 0u, 0u, 3u + (n)),                   \
    UX_EX_ENDPOINT_DESC((n), UX_BULK_ENDPOINT, (mps), 0u),                                    \
    UX_EX_ENDPOINT_DESC(0x80u + (n), UX_BULK_ENDPOINT, (mps), 0u)

#define CDC_FRAMEWORK(mps, interval)                                                         \
    UX_EX_DEVICE_DESC(0xefu, 2u, 1u, UX_EX_VID_WCH, 0xfe63u, 0x0100u, 1u, 2u, 3u, 1u),       \
    UX_EX_QUALIFIER_DESC(0xefu, 2u, 1u, 1u),                                                  \
    UX_EX_CONFIG_DESC(CONFIG_LENGTH, 2u * PORT_COUNT, 1u, 0u, 0x80u, 50u),                   \
    CDC_PORT(1u, mps, interval), CDC_PORT(2u, mps, interval),                                 \
    CDC_PORT(3u, mps, interval), CDC_PORT(4u, mps, interval),                                 \
    CDC_PORT(5u, mps, interval), CDC_PORT(6u, mps, interval),                                 \
    CDC_PORT(7u, mps, interval)

static UCHAR fs_framework[] = {CDC_FRAMEWORK(FS_PACKET, 16u)};
static UCHAR hs_framework[] = {CDC_FRAMEWORK(HS_PACKET, 8u)};
static UCHAR strings[] =
    "\x09\x04\x01\x03" "WCH"
    "\x09\x04\x02\x12" "WCH USBX Multi CDC"
    "\x09\x04\x03\x0a" "WCHMC00701"
    "\x09\x04\x04\x0a" "CDC Port 1"
    "\x09\x04\x05\x0a" "CDC Port 2"
    "\x09\x04\x06\x0a" "CDC Port 3"
    "\x09\x04\x07\x0a" "CDC Port 4"
    "\x09\x04\x08\x0a" "CDC Port 5"
    "\x09\x04\x09\x0a" "CDC Port 6"
    "\x09\x04\x0a\x0a" "CDC Port 7";
/* clang-format on */

_Static_assert(sizeof(fs_framework) == 28u + CONFIG_LENGTH &&
                   sizeof(hs_framework) == 28u + CONFIG_LENGTH,
               "CDC framework size");
_Static_assert(UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH >= CONFIG_LENGTH, "EP0 buffer too small");

typedef struct
{
    TX_THREAD thread;
    TX_SEMAPHORE ready;
    UX_SLAVE_CLASS_CDC_ACM *volatile cdc;
    volatile ULONG generation;
    volatile UINT dtr;
    volatile ULONG echoed;
    volatile ULONG discarded;
} cdc_port_t;

static cdc_port_t ports[PORT_COUNT];
static EXAMPLE_STACK_ALIGN UCHAR stacks[PORT_COUNT][UX_EX_STACK_MEDIUM];
static UX_EX_POOL_ATTR UCHAR pool[32u * 1024u];
static UX_EX_DMA_ALIGN UCHAR packets[PORT_COUNT][HS_PACKET];

/** @brief USBX 在数据接口激活 CDC 类。接口 1、3、…、13 对应数组下标 0 到 6。 */
static cdc_port_t *port_of(UX_SLAVE_CLASS_CDC_ACM *cdc)
{
    UINT number =
        cdc->ux_slave_class_cdc_acm_interface->ux_slave_interface_descriptor.bInterfaceNumber;
    return &ports[number / 2u];
}

/** @brief 每次重新枚举从 DTR 关闭开始，收到主机控制请求后再开启回显。 */
static void activate(VOID *instance)
{
    UX_SLAVE_CLASS_CDC_ACM *cdc = instance;
    cdc_port_t *port = port_of(cdc);
    ++port->generation;
    port->dtr = 0;
    port->cdc = cdc;
    (void)tx_semaphore_ceiling_put(&port->ready, 1u);
    if (port == &ports[0])
        ux_example_state_notify(UX_DEVICE_CONFIGURED);
}

/** @brief USBX 已撤销两个数据端点的请求，旧线程醒来后不得重发上次连接的数据。 */
static void deactivate(VOID *instance)
{
    cdc_port_t *port = port_of(instance);
    port->cdc = UX_NULL;
    port->dtr = 0;
    ++port->generation;
}

/** @brief 由 EP0 控制线程调用。只在本路 DTR 跳变时取消旧请求，不受 RTS 和波特率影响。 */
static void line_changed(VOID *instance)
{
    UX_SLAVE_CLASS_CDC_ACM *cdc = instance;
    cdc_port_t *port = port_of(cdc);
    UINT dtr = cdc->ux_slave_class_cdc_acm_data_dtr_state;
    if (port->cdc != cdc || port->dtr == dtr)
        return;
    port->dtr = dtr;
    ++port->generation;
    /* 拉高时重新挂接收，保证第一包归属新会话。拉低时同时撤销尚未发出的回显。 */
    for (UX_SLAVE_ENDPOINT *ep =
             cdc->ux_slave_class_cdc_acm_interface->ux_slave_interface_first_endpoint;
         ep; ep = ep->ux_slave_endpoint_next_endpoint)
    {
        UX_SLAVE_TRANSFER *request = &ep->ux_slave_endpoint_transfer_request;
        if (request->ux_slave_transfer_request_status == UX_TRANSFER_STATUS_PENDING)
            ux_device_stack_transfer_abort(request, UX_TRANSFER_APPLICATION_RESET);
    }
}

/** @brief 注册七份类实例。USBX 通过各 IAD 的首个接口号分发控制请求。 */
static void start_device(void)
{
    static UX_SLAVE_CLASS_CDC_ACM_PARAMETER callbacks = {
        .ux_slave_class_cdc_acm_instance_activate = activate,
        .ux_slave_class_cdc_acm_instance_deactivate = deactivate,
        .ux_slave_class_cdc_acm_parameter_change = line_changed,
    };
    ux_example_stack_cfg_t cfg = {
        .pool = pool,
        .pool_size = sizeof(pool),
        .hs_framework = hs_framework,
        .hs_framework_len = sizeof(hs_framework),
        .fs_framework = fs_framework,
        .fs_framework_len = sizeof(fs_framework),
        .string_framework = strings,
        .string_framework_len = sizeof(strings) - 1u,
        .language_framework = ux_example_lang_en_us,
        .language_framework_len = sizeof(ux_example_lang_en_us),
        .change_callback = ux_example_device_change_callback,
    };
    EXAMPLE_CHECK(ux_example_stack_start(&cfg));
    for (UINT i = 0; i < PORT_COUNT; ++i)
        EXAMPLE_CHECK(ux_device_stack_class_register(_ux_system_slave_class_cdc_acm_name,
                                                     ux_device_class_cdc_acm_entry, 1u, 2u * i,
                                                     &callbacks));
    EXAMPLE_CHECK(ux_example_dcd_start(0u));
}

/** @brief 每个线程只使用自己的收发缓冲，一次读取一个最大包，关闭 DTR 时仍接收并丢弃。
 *  @param index 从零开始的端口下标。
 */
static void echo_thread(ULONG index)
{
    cdc_port_t *port = &ports[index];
    UCHAR *data = packets[index];
    if (index == 0u)
        start_device();
    for (;;)
    {
        UX_SLAVE_CLASS_CDC_ACM *cdc = port->cdc;
        if (!cdc)
        {
            tx_semaphore_get(&port->ready, TX_WAIT_FOREVER);
            continue;
        }
        ULONG generation = port->generation;
        ULONG size =
            _ux_system_slave->ux_system_slave_speed == UX_HIGH_SPEED_DEVICE ? HS_PACKET : FS_PACKET;
        ULONG actual = 0;
        UINT status = ux_device_class_cdc_acm_read(cdc, data, size, &actual);
        if (generation != port->generation)
            continue;
        if (status != UX_SUCCESS)
        {
            tx_thread_sleep(1u);
            continue;
        }
        if (!port->dtr || !actual)
        {
            port->discarded += actual;
            continue;
        }
        ULONG sent = 0;
        status = ux_device_class_cdc_acm_write(cdc, data, actual, &sent);
        if (status == UX_SUCCESS)
            port->echoed += sent;
        else if (generation == port->generation)
            tx_thread_sleep(1u);
    }
}

/** @brief 用控制线程优先级作抢占阈值，保证从检查会话到提交请求之间不会拆除接口。 */
UINT example_init(void)
{
    static CHAR names[PORT_COUNT][5] = {"cdc1", "cdc2", "cdc3", "cdc4", "cdc5", "cdc6", "cdc7"};
    for (UINT i = 0; i < PORT_COUNT; ++i)
    {
        UINT status = tx_semaphore_create(&ports[i].ready, names[i], 0u);
        if (status != TX_SUCCESS)
            return status;
        status = tx_thread_create(&ports[i].thread, names[i], echo_thread, i, stacks[i],
                                  sizeof(stacks[i]), UX_EX_RX_PRIORITY, UX_EX_CTRL_PRIORITY,
                                  TX_NO_TIME_SLICE, TX_AUTO_START);
        if (status != TX_SUCCESS)
            return status;
    }
    return TX_SUCCESS;
}
