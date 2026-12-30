/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief 单接口 WinUSB 七路回显。每路独占同号的批量 OUT、IN 和一块 DMA 缓冲。
 */
#include "ux_example_common.h"
#include "ux_winusb_ms.h"

enum
{
    CHANNELS = 7u,
    PACKET = 512u,
    CONFIG_SIZE = 9u + 9u + 2u * CHANNELS * 7u
};

_Static_assert(UX_MAX_DEVICE_ENDPOINTS >= 2u * CHANNELS, "WinUSB needs 14 endpoint addresses");
_Static_assert(UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH >= CONFIG_SIZE, "EP0 buffer too small");

/* clang-format off */
#define BULK_PAIR(n, mps)                                                                    \
    UX_EX_ENDPOINT_DESC((n), UX_BULK_ENDPOINT, (mps), 0u),                                   \
    UX_EX_ENDPOINT_DESC(0x80u | (n), UX_BULK_ENDPOINT, (mps), 0u)

#define FRAMEWORK(mps)                                                                       \
    UX_EX_DEVICE_DESC(0u, 0u, 0u, UX_EX_VID_WCH, 0xfe64u, 0x0100u, 1u, 2u, 3u, 1u),         \
    UX_EX_QUALIFIER_DESC(0u, 0u, 0u, 1u),                                                    \
    UX_EX_CONFIG_DESC(CONFIG_SIZE, 1u, 1u, 0u, 0x80u, 50u),                                  \
    UX_EX_INTERFACE_DESC(0u, 0u, 2u * CHANNELS, 0xffu, 0u, 0u, 0u),                          \
    BULK_PAIR(1u, mps), BULK_PAIR(2u, mps), BULK_PAIR(3u, mps), BULK_PAIR(4u, mps),         \
    BULK_PAIR(5u, mps), BULK_PAIR(6u, mps), BULK_PAIR(7u, mps)

static UCHAR fs_framework[] = {FRAMEWORK(64u)};
static UCHAR hs_framework[] = {FRAMEWORK(PACKET)};
static UCHAR strings[] =
    "\x09\x04\x01\x03" "WCH"
    "\x09\x04\x02\x15" "WCH WinUSB 7 Channels"
    "\x09\x04\x03\x0a" "WCHWUSB701"
    "\x00\x00\xee\x08" "MSFT100\x20";
/* clang-format on */

_Static_assert(sizeof(hs_framework) == 28u + CONFIG_SIZE &&
                   sizeof(fs_framework) == 28u + CONFIG_SIZE,
               "WinUSB framework size");

typedef struct
{
    TX_THREAD thread;
    TX_SEMAPHORE ready;
    UX_SLAVE_TRANSFER *out;
    UX_SLAVE_TRANSFER *in;
    volatile ULONG echoed;
} channel_t;

static channel_t channels[CHANNELS];
static EXAMPLE_STACK_ALIGN UCHAR stacks[CHANNELS][UX_EX_STACK_MEDIUM];
static UX_EX_POOL_ATTR UCHAR pool[16u * 1024u];
static UX_EX_DMA_ALIGN UCHAR packets[CHANNELS][PACKET];
static volatile ULONG generation;
static volatile UINT active;

/** @brief 按端点地址配对。控制线程确认七对端点齐全后才唤醒工作线程。 */
static UINT activate(UX_SLAVE_INTERFACE *itf)
{
    UX_SLAVE_TRANSFER *pipes[2][CHANNELS] = {0};
    for (UX_SLAVE_ENDPOINT *ep = itf->ux_slave_interface_first_endpoint; ep;
         ep = ep->ux_slave_endpoint_next_endpoint)
    {
        UINT address = ep->ux_slave_endpoint_descriptor.bEndpointAddress;
        UINT number = address & 0x7fu;
        UINT in = address >> 7;
        if (!number || number > CHANNELS || pipes[in][number - 1u] ||
            ep->ux_slave_endpoint_descriptor.wMaxPacketSize > PACKET ||
            ep->ux_slave_endpoint_descriptor.bmAttributes != UX_BULK_ENDPOINT)
            return UX_NO_CLASS_MATCH;
        pipes[in][number - 1u] = &ep->ux_slave_endpoint_transfer_request;
    }
    for (UINT i = 0; i < CHANNELS; ++i)
    {
        if (!pipes[0][i] || !pipes[1][i])
            return UX_NO_CLASS_MATCH;
        channels[i].out = pipes[0][i];
        channels[i].in = pipes[1][i];
    }
    itf->ux_slave_interface_class_instance = channels;
    active = 1u;
    ux_example_state_notify(UX_DEVICE_CONFIGURED);
    for (UINT i = 0; i < CHANNELS; ++i)
        (void)tx_semaphore_ceiling_put(&channels[i].ready, 1u);
    return UX_SUCCESS;
}

/** @brief 配置撤销时先使旧会话失效，再解除各方向的阻塞。 */
static UINT class_entry(UX_SLAVE_CLASS_COMMAND *cmd)
{
    switch (cmd->ux_slave_class_command_request)
    {
    case UX_SLAVE_CLASS_COMMAND_INITIALIZE:
        cmd->ux_slave_class_command_class_ptr->ux_slave_class_instance = channels;
        return UX_SUCCESS;
    case UX_SLAVE_CLASS_COMMAND_QUERY:
        return cmd->ux_slave_class_command_class == 0xffu ? UX_SUCCESS : UX_NO_CLASS_MATCH;
    case UX_SLAVE_CLASS_COMMAND_ACTIVATE:
        return activate(cmd->ux_slave_class_command_interface);
    case UX_SLAVE_CLASS_COMMAND_DEACTIVATE:
        if (active)
        {
            active = 0u;
            ++generation;
            for (UINT i = 0; i < CHANNELS; ++i)
            {
                ux_device_stack_transfer_abort(channels[i].out, UX_TRANSFER_BUS_RESET);
                ux_device_stack_transfer_abort(channels[i].in, UX_TRANSFER_BUS_RESET);
            }
        }
        return UX_SUCCESS;
    case UX_SLAVE_CLASS_COMMAND_UNINITIALIZE:
        return UX_SUCCESS;
    default:
        return UX_FUNCTION_NOT_SUPPORTED;
    }
}

/** @brief 由第一个工作线程注册唯一接口和 Microsoft OS 1.0 描述符。 */
static void start_device(void)
{
    static UCHAR name[] = "WinUSB";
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
    EXAMPLE_CHECK(
        ux_device_stack_microsoft_extension_register(WINUSB_VENDOR_CODE, winusb_vendor_request));
    EXAMPLE_CHECK(ux_device_stack_class_register(name, class_entry, 1u, 0u, UX_NULL));
    EXAMPLE_CHECK(ux_example_dcd_start(0u));
}

/** @brief 一次收一个最大包，按实际长度从同号 IN 返回。主机不读只阻塞本路。
 *  @param index 通道下标，0～6 分别对应 EP1～EP7。
 */
static void echo_thread(ULONG index)
{
    channel_t *ch = &channels[index];
    if (!index)
        start_device();
    for (;;)
    {
        while (!active)
            EXAMPLE_CHECK(tx_semaphore_get(&ch->ready, TX_WAIT_FOREVER));
        ULONG session = generation;
        UX_SLAVE_TRANSFER *out = ch->out;
        ULONG size =
            out->ux_slave_transfer_request_endpoint->ux_slave_endpoint_descriptor.wMaxPacketSize;
        out->ux_slave_transfer_request_data_pointer = packets[index];
        UINT status = ux_device_stack_transfer_request(out, size, size);
        if (generation != session)
            continue;
        if (status != UX_SUCCESS)
        {
            tx_thread_sleep(1u);
            continue;
        }
        ULONG n = out->ux_slave_transfer_request_actual_length;
        if (!n)
            continue;
        /* 主机按原长度下读，不在整包后插入 ZLP。IN 完成后才能复用这一块缓冲。 */
        ch->in->ux_slave_transfer_request_data_pointer = packets[index];
        status = ux_device_stack_transfer_request(ch->in, n, n);
        if (status == UX_SUCCESS && generation == session)
            ch->echoed += ch->in->ux_slave_transfer_request_actual_length;
        else if (generation == session)
            tx_thread_sleep(1u);
    }
}

/** @brief 用控制线程优先级作抢占阈值，保护会话检查到提交请求之间的端点引用。 */
UINT example_init(void)
{
    static CHAR names[CHANNELS][4] = {"ep1", "ep2", "ep3", "ep4", "ep5", "ep6", "ep7"};
    for (UINT i = 0; i < CHANNELS; ++i)
    {
        UINT status = tx_semaphore_create(&channels[i].ready, names[i], 0u);
        if (status != TX_SUCCESS)
            return status;
        status = tx_thread_create(&channels[i].thread, names[i], echo_thread, i, stacks[i],
                                  sizeof(stacks[i]), UX_EX_RX_PRIORITY, UX_EX_CTRL_PRIORITY,
                                  TX_NO_TIME_SLICE, TX_AUTO_START);
        if (status != TX_SUCCESS)
            return status;
    }
    return TX_SUCCESS;
}
