/**
 * SPDX-License-Identifier: Apache-2.0
 * @file usbx.c
 * @brief CH32V317 USBHS 设备回显，支持 USBX CDC ACM 和 WinUSB 两种独立配置。
 */
/* 旧 MRS3 工程链接整个示例目录，未启用 USBX 时不能引入其头文件和应用入口。 */
#ifdef WCH_USBX
#include "../example.h"
#include "ux_dcd_wch.h"
#include "ux_device_stack.h"
#include "ux_system.h"

#include <stdint.h>
#include <string.h>

/* 读到短包立即回送。未填满块的整包在读请求超时后交付，超时从提交时算起。 */
#define READ_TIMEOUT 2u

static _Alignas(16) UCHAR memory[3072];
static UCHAR languages[] = {9, 4};
static volatile ULONG generation;
static volatile UINT active;
volatile ULONG example_count;

#ifdef WCH_USBX_WINUSB
/* 仅供 EVT 开发板试验。用独立设备版本和序列号区分 CDC，产品须换用授权标识。 */
/* clang-format off */
#define BULK_FRAMEWORK(lo, hi)                                                                    \
    {                                                                                             \
        18, 1, 0, 2, 0, 0, 0, 64, 0x86, 0x1a, 0x0c, 0xfe, 1, 1, 1, 2, 3, 1, /* 设备 */              \
        10, 6, 0, 2, 0, 0, 0, 64, 1, 0,                                   /* 限定符 */               \
        9, 2, 32, 0, 1, 1, 0, 0x80, 50,                                   /* 配置 */                \
        9, 4, 0, 0, 2, 0xff, 0, 0, 0,                                     /* 厂商接口 */              \
        7, 5, 0x01, 2, lo, hi, 0,                                         /* OUT */               \
        7, 5, 0x82, 2, lo, hi, 0                                          /* IN */                \
    }
/* clang-format on */
static UCHAR high_speed[] = BULK_FRAMEWORK(0, 2);
static UCHAR full_speed[] = BULK_FRAMEWORK(64, 0);
static UCHAR winusb_name[] = "WinUSB";
/* OS 1.0 的 0xEE 字符串使用 LANGID 0。USBX 将每字节展开成 UTF-16LE，最后一字节
 * 0x20 对应 bMS_VendorCode，展开后高字节恰好是保留的 0。 */
static UCHAR strings[] = "\x09\x04\x01\x03"
                         "WCH"
                         "\x09\x04\x02\x0e"
                         "V317 USBX Bulk"
                         "\x09\x04\x03\x0a"
                         "V317UX0101"
                         "\x00\x00\xee\x08"
                         "MSFT100\x20";

static const UCHAR compatible[40] = {
    40, 0, 0, 0, 0, 1, 4, 0, 1, [16] = 0, 1, 'W', 'I', 'N', 'U', 'S', 'B'};
static const struct
{
    UCHAR header[20];
    uint16_t property[20];
    UCHAR length[4];
    uint16_t guid[39];
} properties = {{142, 0, 0, 0, 0, 1, 5, 0, 1, 0, 132, 0, 0, 0, 1, 0, 0, 0, 40, 0},
                u"DeviceInterfaceGUID",
                {78, 0, 0, 0},
                u"{F7ADB823-FFAC-4625-A5EA-28D0368F363A}"};
_Static_assert(sizeof(properties) == 142 &&
                   sizeof(properties) <= UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH,
               "OS feature descriptor size");

/** @brief 按 Microsoft OS 1.0 规范回应设备兼容 ID 和接口扩展属性的分段查询。
 *  @param size USBX 提供的容量，返回实际复制的字节数。
 *  @return 成功返回 UX_SUCCESS，无效请求交由控制端点 STALL。
 */
static UINT winusb_vendor(ULONG request, ULONG value, ULONG index, ULONG length, UCHAR *data,
                          ULONG *size)
{
    const UX_SLAVE_ENDPOINT *ep0 =
        &_ux_system_slave->ux_system_slave_device.ux_slave_device_control_endpoint;
    UCHAR type = ep0->ux_slave_endpoint_transfer_request.ux_slave_transfer_request_setup[0];
    if (request != 0x20 || value || !length ||
        !((index == 4 && type == 0xc0) || (index == 5 && (type == 0xc1 || type == 0xc0))))
        return UX_INVALID_PARAMETER;
    ULONG bytes = index == 4 ? sizeof(compatible) : sizeof(properties);
    if (bytes > length)
        bytes = length;
    if (bytes > *size)
        return UX_MEMORY_INSUFFICIENT;
    memcpy(data, index == 4 ? compatible : (const UCHAR *)&properties, bytes);
    *size = bytes;
    return UX_SUCCESS;
}

static struct
{
    UX_SLAVE_TRANSFER *in, *out;
} bulk;

/** @brief 仅认领接口 0 的一对批量端点。每个方向各由一个线程独占。 */
static UINT winusb_class(UX_SLAVE_CLASS_COMMAND *cmd)
{
    switch (cmd->ux_slave_class_command_request)
    {
    case UX_SLAVE_CLASS_COMMAND_INITIALIZE:
        cmd->ux_slave_class_command_class_ptr->ux_slave_class_instance = &bulk;
        return UX_SUCCESS;
    case UX_SLAVE_CLASS_COMMAND_QUERY:
        return cmd->ux_slave_class_command_class == 0xff ? UX_SUCCESS : UX_NO_CLASS_MATCH;
    case UX_SLAVE_CLASS_COMMAND_ACTIVATE:
    {
        UX_SLAVE_INTERFACE *itf = cmd->ux_slave_class_command_interface;
        UX_SLAVE_ENDPOINT *out = itf->ux_slave_interface_first_endpoint;
        UX_SLAVE_ENDPOINT *in = out ? out->ux_slave_endpoint_next_endpoint : UX_NULL;
        if (!in || out->ux_slave_endpoint_descriptor.bEndpointAddress != 1 ||
            in->ux_slave_endpoint_descriptor.bEndpointAddress != 0x82)
            return UX_NO_CLASS_MATCH;
        itf->ux_slave_interface_class_instance = &bulk;
        bulk.out = &out->ux_slave_endpoint_transfer_request;
        bulk.in = &in->ux_slave_endpoint_transfer_request;
        bulk.out->ux_slave_transfer_request_timeout = READ_TIMEOUT;
        active = 1;
        return UX_SUCCESS;
    }
    case UX_SLAVE_CLASS_COMMAND_DEACTIVATE:
        if (!active)
            return UX_SUCCESS;
        active = 0;
        ++generation;
        ux_device_stack_transfer_abort(bulk.in, UX_TRANSFER_BUS_RESET);
        ux_device_stack_transfer_abort(bulk.out, UX_TRANSFER_BUS_RESET);
        return UX_SUCCESS;
    case UX_SLAVE_CLASS_COMMAND_UNINITIALIZE:
        return UX_SUCCESS;
    default:
        return UX_FUNCTION_NOT_SUPPORTED;
    }
}

/** @brief 应用提供字对齐的 DMA 缓冲，直到请求完成或取消才交还。 */
static UINT bulk_transfer(UX_SLAVE_TRANSFER *request, UCHAR *data, ULONG size, ULONG *actual)
{
    request->ux_slave_transfer_request_data_pointer = data;
    /* 主机知道返回长度。使用相等的设备与主机长度，整包后无需补零长度包。 */
    UINT status = ux_device_stack_transfer_request(request, size, size);
    *actual = request->ux_slave_transfer_request_actual_length;
    return status;
}

/** @brief 读取一个对齐的块。超时后仍需交付已接收的整包。 */
static UINT read_block(UCHAR *data, ULONG size, ULONG *actual)
{
    return bulk_transfer(bulk.out, data, size, actual);
}

/** @brief 同步发送一个块，返回前不允许更改 DMA 数据。 */
static UINT write_block(UCHAR *data, ULONG size, ULONG *actual)
{
    return bulk_transfer(bulk.in, data, size, actual);
}

#else
#include "ux_device_class_cdc_acm.h"

/* 沿用 CH32V307EVT-3.22 SimulateCDC 的演示 VID/PID。产品须换用获授权的标识。
 * IAD 将接口 0 和 1 绑定给同一 CDC 类。不同方向采用独立端点编号。 */
/* clang-format off */
#define CDC_FRAMEWORK(lo, hi, interval)                                                           \
    {                                                                                             \
        18, 1, 0, 2, 2, 2, 0, 64, 0x86, 0x1a, 0x0c, 0xfe, 0, 1, 1, 2, 0, 1, /* 设备 */              \
        10, 6, 0, 2, 2, 2, 0, 64, 1, 0,                                   /* 限定符 */               \
        9, 2, 75, 0, 2, 1, 0, 0x80, 50,                                   /* 配置 */                \
        8, 11, 0, 2, 2, 2, 1, 0,                                          /* IAD */               \
        9, 4, 0, 0, 1, 2, 2, 1, 0,                                        /* 通信接口 */              \
        5, 0x24, 0, 0x10, 1, 5, 0x24, 1, 0, 1,                            /* Header、Call Management */\
        4, 0x24, 2, 2, 5, 0x24, 6, 0, 1,                                  /* ACM、Union */         \
        7, 5, 0x83, 3, 16, 0, interval,                                   /* 中断 IN */             \
        9, 4, 1, 0, 2, 10, 0, 0, 0,                                       /* 数据接口 */              \
        7, 5, 0x01, 2, lo, hi, 0,                                         /* OUT */               \
        7, 5, 0x82, 2, lo, hi, 0                                          /* IN */                \
    }
/* clang-format on */
static UCHAR high_speed[] = CDC_FRAMEWORK(0, 2, 8);
static UCHAR full_speed[] = CDC_FRAMEWORK(64, 0, 16);
static UCHAR strings[] = "\x09\x04\x01\x03"
                         "WCH"
                         "\x09\x04\x02\x0e"
                         "V317 USBX Echo";
static UX_SLAVE_CLASS_CDC_ACM *serial;

/** @brief CDC 数据接口激活后设置同步读超时，虚拟波特率不改变 USB 总线速率。 */
static void activate(VOID *instance)
{
    example_check(ux_device_class_cdc_acm_ioctl(
        instance, UX_SLAVE_CLASS_CDC_ACM_IOCTL_SET_READ_TIMEOUT, (VOID *)READ_TIMEOUT));
    serial = instance;
    active = 1;
}

/** @brief 类驱动已取消挂起的传输。旧配置排队的回显不得跨配置发送。 */
static void deactivate(VOID *instance)
{
    (void)instance;
    active = 0;
    serial = UX_NULL;
    ++generation;
}

static UINT read_block(UCHAR *data, ULONG size, ULONG *actual)
{
    return ux_device_class_cdc_acm_read(serial, data, size, actual);
}

static UINT write_block(UCHAR *data, ULONG size, ULONG *actual)
{
    return ux_device_class_cdc_acm_write(serial, data, size, actual);
}
#endif

/** @brief 在线程中安装所选设备类，最后使能上拉，避免过早接收 SETUP。 */
static void init_device(void)
{
    example_check(ux_system_initialize(memory, sizeof(memory), UX_NULL, 0));
    example_check(ux_device_stack_initialize(high_speed, sizeof(high_speed), full_speed,
                                             sizeof(full_speed), strings, sizeof(strings) - 1,
                                             languages, sizeof(languages), UX_NULL));
#ifdef WCH_USBX_WINUSB
    example_check(ux_device_stack_microsoft_extension_register(0x20, winusb_vendor));
    example_check(ux_device_stack_class_register(winusb_name, winusb_class, 1, 0, UX_NULL));
#else
    static UX_SLAVE_CLASS_CDC_ACM_PARAMETER parameters = {activate, deactivate, UX_NULL};
    example_check(ux_device_stack_class_register(_ux_system_slave_class_cdc_acm_name,
                                                 ux_device_class_cdc_acm_entry, 1, 0, &parameters));
#endif
    example_check(wch_usbhs_start());
}

/** @brief 发送线程和接收线程共享三个槽位，用信号量交接所有权。 */
enum
{
#ifdef TX_ENABLE_EVENT_TRACE
    BLOCK_SIZE = 3072,
    SEND_STACK_SIZE = 1536,
#else
    BLOCK_SIZE = 6144,
    SEND_STACK_SIZE = 1024,
#endif
    BLOCKS = 3
};
_Static_assert(BLOCK_SIZE % 512 == 0, "USBHS OUT blocks must hold full packets");
static TX_THREAD application, sender;
static TX_SEMAPHORE free_blocks, ready_blocks;
static _Alignas(16) UCHAR stack[1536], send_stack[SEND_STACK_SIZE];
static _Alignas(4) UCHAR buffer[BLOCKS][BLOCK_SIZE];
static ULONG lengths[BLOCKS], generations[BLOCKS];

/** @brief 发送线程在 USBX 交还缓冲后才能释放该槽位。 */
static void send_entry(ULONG input)
{
    (void)input;
    for (UINT i = 0;; i = (i + 1) % BLOCKS)
    {
        example_check(tx_semaphore_get(&ready_blocks, TX_WAIT_FOREVER));
        ULONG sent = 0;
        if (active && generations[i] == generation &&
            write_block(buffer[i], lengths[i], &sent) == UX_SUCCESS)
            example_count += sent;
        example_check(tx_semaphore_put(&free_blocks));
    }
}

/** @brief 接收线程在上一块发送时提交下一次 OUT 请求。 */
static void echo_entry(ULONG input)
{
    (void)input;
    init_device();
    for (UINT i = 0;; i = (i + 1) % BLOCKS)
    {
        example_check(tx_semaphore_get(&free_blocks, TX_WAIT_FOREVER));
        for (;;)
        {
            if (!active)
            {
                tx_thread_sleep(1);
                continue;
            }
            generations[i] = generation;
            lengths[i] = 0;
            UINT status = read_block(buffer[i], BLOCK_SIZE, &lengths[i]);
            if ((status == UX_SUCCESS || status == UX_TRANSFER_TIMEOUT) && lengths[i])
                break;
            if (status != UX_SUCCESS && status != UX_TRANSFER_TIMEOUT)
                tx_thread_sleep(1);
        }
        example_check(tx_semaphore_put(&ready_blocks));
    }
}

/** @brief USBX 由应用线程启动，所有对象和 DMA 缓冲区具有静态寿命。 */
void tx_application_define(void *first_unused_memory)
{
    (void)first_unused_memory;
    example_init();
    example_check(tx_semaphore_create(&free_blocks, "empty", BLOCKS));
    example_check(tx_semaphore_create(&ready_blocks, "ready", 0));
    /* 控制线程优先级为 3。收发线程进入同步 USBX 调用后，到首次阻塞前
     * 不允许控制线程拆除端点。USBHS 中断仍能随时运行。 */
    example_check(tx_thread_create(&application, "receive", echo_entry, 0, stack, sizeof(stack), 5,
                                   3, TX_NO_TIME_SLICE, TX_AUTO_START));
    example_check(tx_thread_create(&sender, "send", send_entry, 0, send_stack, sizeof(send_stack),
                                   6, 3, TX_NO_TIME_SLICE, TX_AUTO_START));
}
#endif /* WCH_USBX */
