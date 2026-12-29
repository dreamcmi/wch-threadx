/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo 网络字节序转换示例（NX_CHANGE_ULONG_ENDIAN / NX_CHANGE_USHORT_ENDIAN /
 * IP_ADDRESS）。
 */
#include "nx_example_common.h"

#define TAG "NX_ENDIAN"

static TX_THREAD g_app_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_app_stack[NX_EX_APP_STACK_SIZE];

static NX_PACKET_POOL g_pool;
static EXAMPLE_STACK_ALIGN NX_EXAMPLE_DMA UCHAR g_pool_area[NX_EX_POOL_BYTES];

/** @brief 演示用定长二进制网络协议头（按网络大端字节序在线路上传输）。 */
typedef struct
{
    USHORT magic;
    USHORT port;
    ULONG ipv4;
    ULONG seq;
} demo_wire_header_t;

/** @brief 将主机字节序字段编码为大端网络帧并写入数据包，再提取还原校验。 */
static void run_endian_self_test(void)
{
    const USHORT host_magic = 0x5743u; /* "WC" */
    const USHORT host_port = 5007u;    /* 0x138F */
    const ULONG host_ip = IP_ADDRESS(192u, 168u, 41u, 7u);
    const ULONG host_seq = 0x12345678UL;

    /* 1. 演示原地宏 NX_CHANGE_USHORT_ENDIAN / NX_CHANGE_ULONG_ENDIAN（小端 CPU 上交换字节序）。 */
    demo_wire_header_t wire;
    wire.magic = host_magic;
    wire.port = host_port;
    wire.ipv4 = host_ip;
    wire.seq = host_seq;

    NX_CHANGE_USHORT_ENDIAN(wire.magic);
    NX_CHANGE_USHORT_ENDIAN(wire.port);
    NX_CHANGE_ULONG_ENDIAN(wire.ipv4);
    NX_CHANGE_ULONG_ENDIAN(wire.seq);

    /* 在线路字节视角下，IPv4 192.168.41.7 依次为 0xC0, 0xA8, 0x29, 0x07。 */
    const UCHAR *raw = (const UCHAR *)&wire;
    EXAMPLE_ASSERT(raw[0] == 0x57u && raw[1] == 0x43u);
    EXAMPLE_ASSERT(raw[2] == 0x13u && raw[3] == 0x8Fu);
    EXAMPLE_ASSERT(raw[4] == 192u && raw[5] == 168u && raw[6] == 41u && raw[7] == 7u);
    EXAMPLE_ASSERT(raw[8] == 0x12u && raw[9] == 0x34u && raw[10] == 0x56u && raw[11] == 0x78u);

    /* 2. 对比标准 htons / htonl 表达式转换结果，确认与 NetX 宏完全等价。 */
    EXAMPLE_ASSERT(htons(host_port) == wire.port);
    EXAMPLE_ASSERT(htonl(host_ip) == wire.ipv4);
    EXAMPLE_ASSERT(ntohs(wire.port) == host_port);
    EXAMPLE_ASSERT(ntohl(wire.ipv4) == host_ip);

    /* 3. 将网络字节序头部装入 NX_PACKET 再提取解码，验证数据包收发前后的字节序转换。 */
    NX_PACKET *pkt = NX_NULL;
    EXAMPLE_CHECK(nx_packet_allocate(&g_pool, &pkt, NX_UDP_PACKET, example_ms_to_ticks(500u)));
    UINT status =
        nx_packet_data_append(pkt, &wire, sizeof(wire), &g_pool, example_ms_to_ticks(500u));
    if (status != NX_SUCCESS)
    {
        (void)nx_packet_release(pkt);
        EXAMPLE_CHECK(status);
    }

    demo_wire_header_t rx_hdr;
    ULONG copied = 0u;
    status = nx_packet_data_retrieve(pkt, &rx_hdr, &copied);
    /* 处理完接收包后必须立即归还包池。 */
    EXAMPLE_CHECK(nx_packet_release(pkt));
    EXAMPLE_CHECK(status);
    EXAMPLE_ASSERT(copied == sizeof(rx_hdr));

    NX_CHANGE_USHORT_ENDIAN(rx_hdr.magic);
    NX_CHANGE_USHORT_ENDIAN(rx_hdr.port);
    NX_CHANGE_ULONG_ENDIAN(rx_hdr.ipv4);
    NX_CHANGE_ULONG_ENDIAN(rx_hdr.seq);

    EXAMPLE_ASSERT(rx_hdr.magic == host_magic);
    EXAMPLE_ASSERT(rx_hdr.port == host_port);
    EXAMPLE_ASSERT(rx_hdr.ipv4 == host_ip);
    EXAMPLE_ASSERT(rx_hdr.seq == host_seq);

    char ip_str[20];
    nx_example_format_ipv4(rx_hdr.ipv4, ip_str, sizeof(ip_str));
    EXAMPLE_LOG_INFO(TAG, "host_ip=0x%08lx (%s) wire_ip=0x%08lx port=%u seq=0x%08lx", host_ip,
                     ip_str, wire.ipv4, (unsigned)rx_hdr.port, rx_hdr.seq);
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "endian_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    run_endian_self_test();
    EXAMPLE_LOG_INFO(TAG, "byte-order conversion self-test PASSED");

    ULONG cycle = 0u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        (void)tx_thread_sleep(example_ms_to_ticks(1000u));
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_endian", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
