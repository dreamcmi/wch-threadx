/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief WinUSB 七路类串口。EP0 分路控制，批量端点只传原始字节。
 */
#include "winusb_serial.h"
#include "ux_winusb_ms.h"
#include "wch_usbhs.h"
#include <string.h>

/* 配置和接口描述符各 9 字节，每路另有一对 7 字节的批量端点描述符。 */
#define CONFIG_SIZE (9u + 9u + 2u * WS_PORTS * 7u)
#define RX_GAP_US 40u
#define FAST_BLOCK (60u * 1024u)
#define BLOCK (8u * 1024u)

_Static_assert(UX_MAX_DEVICE_ENDPOINTS >= WS_PORTS * 2, "Missing endpoints");
_Static_assert(UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH >= CONFIG_SIZE, "EP0 buffer too small");
_Static_assert(sizeof(ULONG) == 4, "USB1 requires 32-bit words");
_Static_assert(FAST_BLOCK > 0 && FAST_BLOCK % WS_PACKET == 0, "Invalid FAST_BLOCK size");
_Static_assert(BLOCK > 0 && BLOCK % WS_PACKET == 0, "Invalid BLOCK size");

/* clang-format off */
#define WS_PAIR(n, m) \
    UX_EX_ENDPOINT_DESC((n), UX_BULK_ENDPOINT, (m), 0u), \
    UX_EX_ENDPOINT_DESC(0x80u | (n), UX_BULK_ENDPOINT, (m), 0u)
#define WS_FRAMEWORK(m) \
    UX_EX_DEVICE_DESC(0u, 0u, 0u, UX_EX_VID_WCH, 0xfe65u, 0x0100u, 1u, 2u, 3u, 1u), \
    UX_EX_QUALIFIER_DESC(0u, 0u, 0u, 1u), \
    UX_EX_CONFIG_DESC(CONFIG_SIZE, 1u, 1u, 0u, 0x80u, 50u), \
    UX_EX_INTERFACE_DESC(0u, 0u, 2u * WS_PORTS, 0xffu, 0u, 0u, 0u), \
    WS_PAIR(1u, m), WS_PAIR(2u, m), WS_PAIR(3u, m), WS_PAIR(4u, m), \
    WS_PAIR(5u, m), WS_PAIR(6u, m), WS_PAIR(7u, m)

static UCHAR fs_framework[] = {WS_FRAMEWORK(64u)};
static UCHAR hs_framework[] = {WS_FRAMEWORK(WS_PACKET)};
static UCHAR strings[] =
    "\x09\x04\x01\x03" "WCH"
    "\x09\x04\x02\x11" "WCH WinUSB Serial"
    "\x09\x04\x03\x0a" "WCHSER0701"
    "\x00\x00\xee\x08" "MSFT100\x20";
/* clang-format on */

typedef struct
{
    ws_session_t session;
    ULONG *words;
    ULONG size;
    ULONG seed;
    UINT direction;
} block_t;

typedef struct
{
    UX_SLAVE_TRANSFER *out;
    UX_SLAVE_TRANSFER *in;
    volatile ULONG generation;
    volatile UINT opened, lines, bench;
    UCHAR coding[WS_CODING_SIZE];
    ULONG rx, tx;
    TX_THREAD reader, writer;
    TX_EVENT_FLAGS_GROUP events;
    TX_SEMAPHORE free, pending;
    block_t blocks[2];
    UINT head;
    volatile ULONG errors;
    volatile UINT failed;
} port_t;

static port_t ports[WS_PORTS];
static EXAMPLE_STACK_ALIGN UCHAR stacks[WS_PORTS][2][UX_EX_STACK_MEDIUM];
static UX_EX_POOL_ATTR UCHAR pool[16u * 1024u];
/* 仅 EP1 OUT 和 EP2 IN 可突发 DMA。按 USB1 的字类型分配，字节流接口按 UCHAR 访问。 */
static UX_EX_DMA_ALIGN ULONG fast[2][2][FAST_BLOCK / sizeof(ULONG)];
static UX_EX_DMA_ALIGN ULONG normal[WS_PORTS - 2][2][BLOCK / sizeof(ULONG)];
static UX_EX_DMA_ALIGN ULONG frames[WS_PORTS][WS_PACKET / sizeof(ULONG)];
static volatile UINT configured;

/** @brief 控制线程先使旧块过期，再唤醒阻塞的线程。已交给主机的字节无法撤回。 */
static void invalidate(port_t *p)
{
    ++p->generation;
    if (p->out && p->out->ux_slave_transfer_request_status == UX_TRANSFER_STATUS_PENDING)
        ux_device_stack_transfer_abort(p->out, UX_TRANSFER_APPLICATION_RESET);
    if (p->in && p->in->ux_slave_transfer_request_status == UX_TRANSFER_STATUS_PENDING)
        ux_device_stack_transfer_abort(p->in, UX_TRANSFER_APPLICATION_RESET);
}

/** @brief 接口级 Vendor 请求。wValue 高字节选路，低字节是参数，wIndex 恒为零。 */
static UINT control_request(void)
{
    UX_SLAVE_TRANSFER *r =
        &_ux_system_slave->ux_system_slave_device.ux_slave_device_control_endpoint
             .ux_slave_endpoint_transfer_request;
    UCHAR *s = r->ux_slave_transfer_request_setup;
    UCHAR *data = r->ux_slave_transfer_request_data_pointer;
    UINT number = s[3], arg = s[2];
    UINT length = _ux_utility_short_get(s + UX_SETUP_LENGTH);
    if (!configured || !number || number > WS_PORTS || s[4] || s[5])
        return UX_ERROR;
    port_t *p = &ports[number - 1u];
    if (s[0] == WS_REQUEST_IN && s[1] == WS_STATUS && !arg && length == WS_STATUS_SIZE)
    {
        data[0] = number;
        data[1] = p->lines;
        data[2] = p->opened;
        data[3] = p->bench;
        memcpy(data + 4, p->coding, sizeof(p->coding));
        data[11] = WS_VERSION;
        _ux_utility_long_put(data + 12, p->rx);
        _ux_utility_long_put(data + 16, p->tx);
        _ux_utility_long_put(data + 20, p->generation);
        return ux_device_stack_transfer_request(r, WS_STATUS_SIZE, length);
    }
    if (s[0] != WS_REQUEST_OUT || (s[1] != WS_CONFIG && length))
        return UX_ERROR;
    if (s[1] == WS_OPEN || s[1] == WS_CLOSE)
    {
        if (arg)
            return UX_ERROR;
        p->opened = s[1] == WS_OPEN;
        p->lines = p->bench = 0;
        invalidate(p);
        if (p->opened)
        {
            p->rx = p->tx = 0;
            _ux_utility_long_put(p->coding, 115200u);
            p->coding[4] = p->coding[5] = 0;
            p->coding[6] = 8;
            tx_event_flags_set(&p->events, 1u, TX_OR);
        }
        else
            tx_event_flags_set(&p->events, 0u, TX_AND);
        return UX_SUCCESS;
    }
    if (!p->opened)
        return UX_ERROR;
    switch (s[1])
    {
    case WS_LINES:
        if (arg > (WS_DTR | WS_RTS))
            return UX_ERROR;
        if ((p->lines ^ arg) & WS_DTR)
        {
            p->bench = 0;
            invalidate(p);
        }
        p->lines = arg;
        break;
    case WS_PURGE:
        if (arg)
            return UX_ERROR;
        p->bench = 0;
        invalidate(p);
        break;
    case WS_CONFIG:
        if (arg || length != sizeof(p->coding) || !_ux_utility_long_get(data) || data[4] > 2 ||
            data[5] > 4 || data[6] < 5 || data[6] > 8)
            return UX_ERROR;
        memcpy(p->coding, data, sizeof(p->coding));
        break;
    case WS_BENCH:
        if (arg > 1 || !(p->lines & WS_DTR))
            return UX_ERROR;
        p->bench = arg;
        invalidate(p);
        break;
    default:
        return UX_ERROR;
    }
    return UX_SUCCESS;
}

/** @brief 收齐两个方向的端点后启用控制请求，各路上电默认关闭。 */
static UINT activate(UX_SLAVE_INTERFACE *itf)
{
    UX_SLAVE_TRANSFER *pair[2][WS_PORTS] = {0};
    for (UX_SLAVE_ENDPOINT *ep = itf->ux_slave_interface_first_endpoint; ep;
         ep = ep->ux_slave_endpoint_next_endpoint)
    {
        UINT addr = ep->ux_slave_endpoint_descriptor.bEndpointAddress;
        UINT i = (addr & 0x7fu) - 1u;
        if (i >= WS_PORTS || pair[addr >> 7][i] ||
            ep->ux_slave_endpoint_descriptor.bmAttributes != UX_BULK_ENDPOINT ||
            ep->ux_slave_endpoint_descriptor.wMaxPacketSize > WS_PACKET)
            return UX_NO_CLASS_MATCH;
        pair[addr >> 7][i] = &ep->ux_slave_endpoint_transfer_request;
    }
    for (UINT i = 0; i < WS_PORTS; ++i)
    {
        if (!pair[0][i] || !pair[1][i])
            return UX_NO_CLASS_MATCH;
        ports[i].out = pair[0][i];
        ports[i].in = pair[1][i];
    }
    itf->ux_slave_interface_class_instance = ports;
    configured = 1;
    ux_example_state_notify(UX_DEVICE_CONFIGURED);
    return UX_SUCCESS;
}

/** @brief USBX 通过接口 0 分派控制请求，系统 WinUSB 绑定描述符仍用原回调。 */
static UINT class_entry(UX_SLAVE_CLASS_COMMAND *cmd)
{
    switch (cmd->ux_slave_class_command_request)
    {
    case UX_SLAVE_CLASS_COMMAND_INITIALIZE:
        cmd->ux_slave_class_command_class_ptr->ux_slave_class_instance = ports;
        return UX_SUCCESS;
    case UX_SLAVE_CLASS_COMMAND_QUERY:
        return cmd->ux_slave_class_command_class == 0xffu ? UX_SUCCESS : UX_NO_CLASS_MATCH;
    case UX_SLAVE_CLASS_COMMAND_ACTIVATE:
        return activate(cmd->ux_slave_class_command_interface);
    case UX_SLAVE_CLASS_COMMAND_REQUEST:
        return control_request();
    case UX_SLAVE_CLASS_COMMAND_DEACTIVATE:
        configured = 0;
        for (UINT i = 0; i < WS_PORTS; ++i)
        {
            port_t *p = &ports[i];
            p->opened = p->lines = p->bench = 0;
            invalidate(p);
            p->in = p->out = UX_NULL;
            tx_event_flags_set(&p->events, 0u, TX_AND);
        }
        return UX_SUCCESS;
    case UX_SLAVE_CLASS_COMMAND_UNINITIALIZE:
        return UX_SUCCESS;
    default:
        return UX_FUNCTION_NOT_SUPPORTED;
    }
}

static void start_device(void)
{
    static UCHAR name[] = "WinUSB Serial";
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
    EXAMPLE_CHECK(ux_example_dcd_start(RX_GAP_US));
}

static port_t *current(ws_session_t s)
{
    if (!s.port || s.port > WS_PORTS)
        return UX_NULL;
    port_t *p = &ports[s.port - 1];
    return configured && p->opened && p->generation == s.generation ? p : UX_NULL;
}

UINT winusb_serial_wait(UINT port, ws_session_t *s)
{
    if (!port || port > WS_PORTS || !s)
        return UX_INVALID_PARAMETER;
    port_t *p = &ports[port - 1];
    while (!p->opened)
    {
        ULONG bits;
        if (tx_event_flags_get(&p->events, 1, TX_OR, &bits, TX_WAIT_FOREVER) != TX_SUCCESS)
            return UX_TRANSFER_ERROR;
    }
    s->port = port;
    s->generation = p->generation;
    return UX_SUCCESS;
}

UINT winusb_serial_dtr(ws_session_t s)
{
    port_t *p = current(s);
    return p && (p->lines & WS_DTR);
}

/** @brief 当前方向只有一个提交者，控制线程撤销会话时阻塞调用返回错误。
 *  @param terminate 末包正好填满时另发 ZLP，便于完成主机未定长的读请求。
 */
static UINT io(ws_session_t s, UINT send, UCHAR *data, ULONG n, UINT terminate, ULONG *actual)
{
    port_t *p = current(s);
    if (!p)
        return UX_TRANSFER_APPLICATION_RESET;
    UX_SLAVE_TRANSFER *r = send ? p->in : p->out;
    if (!data || !n || ((uintptr_t)data & 3u))
        return UX_INVALID_PARAMETER;
    r->ux_slave_transfer_request_data_pointer = data;
    r->ux_slave_transfer_request_timeout =
        p->bench && (send || n > WS_PACKET) ? 3u * TX_TIMER_TICKS_PER_SECOND : UX_WAIT_FOREVER;
    UINT status = ux_device_stack_transfer_request(r, n, n + terminate);
    if (!current(s))
        return UX_TRANSFER_APPLICATION_RESET;
    if (status == UX_SUCCESS)
    {
        *actual = r->ux_slave_transfer_request_actual_length;
        if (send)
            p->tx += *actual;
        else
            p->rx += *actual;
    }
    return status;
}

UINT winusb_serial_read(ws_session_t s, UCHAR *data, ULONG capacity, ULONG *actual)
{
    if (!actual || capacity < WS_PACKET)
        return UX_INVALID_PARAMETER;
    *actual = 0;
    UINT packet = _ux_system_slave->ux_system_slave_speed == UX_HIGH_SPEED_DEVICE ? WS_PACKET : 64u;
    if (s.port == 1u)
        wch_usbhs_set_rx_gap(RX_GAP_US);
    ULONG n = s.port == 1u && packet == WS_PACKET ? capacity - capacity % packet : packet;
    return io(s, 0, data, n, 0, actual);
}

UINT winusb_serial_write(ws_session_t s, UCHAR *data, ULONG length)
{
    ULONG actual;
    UINT status = io(s, 1, data, length, 1, &actual);
    return status == UX_SUCCESS && actual != length ? UX_TRANSFER_ERROR : status;
}

/** @brief USB1 模式按约定长度收发，不在整包后补 ZLP。 */
static UINT exact(ws_session_t s, UINT send, void *data, ULONG n)
{
    ULONG actual;
    ULONG limit = !send && n < WS_PACKET ? WS_PACKET : n;
    return io(s, send, data, limit, 0, &actual) == UX_SUCCESS && actual == n;
}

enum
{
    STREAM = 0,
    HOST_WRITE = 1,
    HOST_READ = 2,
    ECHO = 3,
    REQUEST = 0x31425355u,
    READY = 0x31594452u,
    START = 0x31214f47u,
    DONE = 0x31444e45u
};

/** @brief 发送线程在生产线程填另一个块时，校验本块全部数据。 */
static void verify(port_t *p, const block_t *b)
{
    const ULONG *words = b->words;
    ULONG diff = 0;
#pragma GCC unroll 16
    for (ULONG i = 0; i < b->size / 4u; ++i)
        diff |= words[i] ^ (b->seed + i);
    if (diff)
        for (ULONG i = 0; i < b->size / 4u; ++i)
            p->errors += words[i] != b->seed + i;
}

/** @brief 每路独立回收 IN，主机暂停一路只耗尽该路的两块缓冲。 */
static void writer(ULONG index)
{
    port_t *p = &ports[index];
    for (UINT tail = 0;; tail ^= 1u)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&p->pending, TX_WAIT_FOREVER));
        block_t *b = &p->blocks[tail];
        if (winusb_serial_dtr(b->session))
        {
            if (b->direction == STREAM)
            {
                UINT status = winusb_serial_write(b->session, (UCHAR *)b->words, b->size);
                if (status != UX_SUCCESS && current(b->session))
                    ++p->errors;
            }
            else if (!p->failed)
            {
                if (b->direction != HOST_READ)
                    verify(p, b);
                if (b->direction != HOST_WRITE && !exact(b->session, 1, b->words, b->size))
                    p->failed = 1;
            }
        }
        EXAMPLE_CHECK(tx_semaphore_put(&p->free));
    }
}

/** @brief 交出当前块，同时切到另一块。计数与队列下标在会话切换时都不重置。 */
static void publish(port_t *p)
{
    p->head ^= 1u;
    EXAMPLE_CHECK(tx_semaphore_put(&p->pending));
}

/** @brief 确认上一批两块都已归还，防止握手和数据共用同一个 IN。 */
static void drain(port_t *p)
{
    EXAMPLE_CHECK(tx_semaphore_get(&p->free, TX_WAIT_FOREVER));
    EXAMPLE_CHECK(tx_semaphore_get(&p->free, TX_WAIT_FOREVER));
    EXAMPLE_CHECK(tx_semaphore_put(&p->free));
    EXAMPLE_CHECK(tx_semaphore_put(&p->free));
}

/** @brief 仅主机显式切换本路模式后接受 USB1。握手、序列和完成帧沿用 ThroughputBench。 */
static void benchmark(port_t *p, ws_session_t s, ULONG capacity)
{
    ULONG *frame = frames[s.port - 1];
    drain(p);
    if (s.port == 1)
        wch_usbhs_set_rx_gap(0);
    if (!exact(s, 0, frame, 16) || frame[0] != REQUEST || frame[1] < HOST_WRITE ||
        frame[1] > ECHO || !frame[2] || frame[2] % 4096 || frame[2] > 64u * 1024u * 1024u)
        return;
    ULONG direction = frame[1], total = frame[2], seed = frame[3];
    frame[0] = READY;
    if (!exact(s, 1, frame, 16))
        return;
    if (direction == HOST_READ && (!exact(s, 0, frame, 16) || frame[0] != START ||
                                   frame[1] != direction || frame[2] != total || frame[3] != seed))
        return;
    p->failed = p->errors = 0;
    for (ULONG offset = 0; offset < total;)
    {
        EXAMPLE_CHECK(tx_semaphore_get(&p->free, TX_WAIT_FOREVER));
        block_t *b = &p->blocks[p->head];
        b->session = s;
        b->size = total - offset < capacity ? total - offset : capacity;
        b->seed = seed + offset / 4u;
        b->direction = direction;
        if (!current(s) || p->failed || (direction != HOST_READ && !exact(s, 0, b->words, b->size)))
        {
            tx_semaphore_put(&p->free);
            p->failed = 1;
            break;
        }
        if (direction == HOST_READ)
        {
            ULONG *words = b->words;
#pragma GCC unroll 16
            for (ULONG i = 0; i < b->size / 4u; ++i)
                words[i] = b->seed + i;
        }
        offset += b->size;
        publish(p);
        if (direction == HOST_READ)
            tx_thread_relinquish();
    }
    drain(p);
    if (!p->failed && current(s))
    {
        frame[0] = DONE;
        frame[4] = p->errors;
        (void)exact(s, 1, frame, 20);
    }
}

/** @brief 读线程负责本路 OUT。DTR 为零时仍接收并丢弃，不向下一次打开补发。 */
static void reader(ULONG index)
{
    port_t *p = &ports[index];
    ULONG capacity = index < 2 ? FAST_BLOCK : BLOCK;
    if (!index)
        start_device();
    for (;;)
    {
        ws_session_t s;
        EXAMPLE_CHECK(winusb_serial_wait(index + 1, &s));
        if (p->bench)
        {
            benchmark(p, s, capacity);
            continue;
        }
        EXAMPLE_CHECK(tx_semaphore_get(&p->free, TX_WAIT_FOREVER));
        block_t *b = &p->blocks[p->head];
        b->session = s;
        b->direction = STREAM;
        UINT rc = winusb_serial_read(s, (UCHAR *)b->words, capacity, &b->size);
        if (rc == UX_SUCCESS && b->size && winusb_serial_dtr(s))
            publish(p);
        else
        {
            EXAMPLE_CHECK(tx_semaphore_put(&p->free));
            if (rc != UX_SUCCESS && current(s))
                tx_thread_sleep(1);
        }
    }
}

/** @brief 同路各有一个读线程和写线程，抢占阈值保护从会话检查到请求提交的区间。 */
UINT example_init(void)
{
    static CHAR names[WS_PORTS][4] = {"ws1", "ws2", "ws3", "ws4", "ws5", "ws6", "ws7"};
    for (UINT i = 0; i < WS_PORTS; ++i)
    {
        port_t *p = &ports[i];
        CHAR *name = names[i];
        UINT rc = tx_event_flags_create(&p->events, name);
        if (rc == TX_SUCCESS)
            rc = tx_semaphore_create(&p->free, name, 2);
        if (rc == TX_SUCCESS)
            rc = tx_semaphore_create(&p->pending, name, 0);
        for (UINT n = 0; n < 2 && rc == TX_SUCCESS; ++n)
        {
            p->blocks[n].words = i < 2 ? fast[i][n] : normal[i - 2][n];
            rc = tx_thread_create(n ? &p->writer : &p->reader, name, n ? writer : reader, i,
                                  stacks[i][n], sizeof(stacks[i][n]), UX_EX_RX_PRIORITY,
                                  UX_EX_CTRL_PRIORITY, TX_NO_TIME_SLICE, TX_AUTO_START);
        }
        if (rc != TX_SUCCESS)
            return rc;
    }
    return TX_SUCCESS;
}
