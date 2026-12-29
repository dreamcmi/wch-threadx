/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo TCP Client 示例：创建、绑定、连接服务端、请求/响应收发与优雅断开。
 */
#include "nx_example_common.h"

#define TAG "NX_TCP_CLI"

#ifndef TCP_CLIENT_SERVER_PORT
#define TCP_CLIENT_SERVER_PORT 5007u
#endif

static TX_THREAD g_app_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_app_stack[NX_EX_APP_STACK_SIZE];

static NX_PACKET_POOL g_pool;
static EXAMPLE_STACK_ALIGN NX_EXAMPLE_DMA UCHAR g_pool_area[NX_EX_POOL_BYTES];

#ifdef NX_ENABLE_DUAL_PACKET_POOL
static NX_PACKET_POOL g_ctrl_pool;
static EXAMPLE_STACK_ALIGN UCHAR g_ctrl_pool_area[NX_EX_CTRL_POOL_BYTES];
#else
static NX_PACKET_POOL g_ctrl_pool;
static UCHAR g_ctrl_pool_area[1];
#endif

static NX_IP g_ip;
static EXAMPLE_STACK_ALIGN UCHAR g_ip_stack[NX_EX_IP_STACK_SIZE];
static _Alignas(4) UCHAR g_arp_cache[NX_EX_ARP_CACHE_SIZE];
static NX_TCP_SOCKET g_client_socket;
static CHAR g_message[] = "Hello from WCH NetX TCP Client\r\n";

/** @brief 在一次总超时内收齐回显，逐段检查长度和内容。 */
static UINT receive_echo(ULONG seq)
{
    CHAR reply[sizeof(g_message)] = {0};
    const ULONG expected = sizeof(g_message) - 1u;
    ULONG received = 0u;
    const ULONG timeout = example_ms_to_ticks(2000u);
    ULONG start = tx_time_get();
    while (received < expected)
    {
        ULONG elapsed = example_ticks_elapsed(start, tx_time_get());
        NX_PACKET *packet = NX_NULL;
        UINT status = elapsed >= timeout
                          ? NX_NO_PACKET
                          : nx_tcp_socket_receive(&g_client_socket, &packet, timeout - elapsed);
        if (status != NX_SUCCESS)
        {
            const char *reason = status == NX_NO_PACKET       ? "timeout"
                                 : status == NX_NOT_CONNECTED ? "closed early"
                                                              : "receive error";
            EXAMPLE_LOG_WARN(TAG, "seq=%lu %s (%lu/%lu B, rc=0x%x)", seq, reason, received,
                             expected, status);
            return status;
        }

        ULONG len = packet->nx_packet_length;
        ULONG copied = 0u;
        if (len == 0u || len > expected - received)
        {
            status = NX_SIZE_ERROR;
        }
        else
        {
            status = nx_packet_data_extract_offset(packet, 0u, reply + received, len, &copied);
            if (status == NX_SUCCESS &&
                (copied != len || memcmp(reply + received, g_message + received, len) != 0))
            {
                status = NX_INVALID_PACKET;
            }
        }
        EXAMPLE_CHECK(nx_packet_release(packet));
        if (status != NX_SUCCESS)
        {
            EXAMPLE_LOG_WARN(TAG, "seq=%lu echo mismatch at offset=%lu (rc=0x%x)", seq, received,
                             status);
            return status;
        }
        received += copied;
    }
    EXAMPLE_LOG_INFO(TAG, "seq=%lu echo rx (%lu B): %s", seq, received, reply);
    return NX_SUCCESS;
}

/** @brief 执行一次完整的 TCP 客户端连接、发送、接收与优雅关闭流程。 */
static UINT tcp_client_roundtrip(ULONG server_ip, UINT server_port, ULONG seq)
{
    char ip_str[20];
    nx_example_format_ipv4(server_ip, ip_str, sizeof(ip_str));

    EXAMPLE_CHECK(nx_tcp_socket_create(&g_ip, &g_client_socket, "tcp_client", NX_IP_NORMAL,
                                       NX_DONT_FRAGMENT, NX_IP_TIME_TO_LIVE, NX_EX_TCP_WINDOW,
                                       NX_NULL, NX_NULL));
    EXAMPLE_CHECK(
        nx_tcp_client_socket_bind(&g_client_socket, NX_ANY_PORT, example_ms_to_ticks(1000u)));

    UINT status = nx_tcp_client_socket_connect(&g_client_socket, server_ip, server_port,
                                               example_ms_to_ticks(3000u));
    if (status != NX_SUCCESS)
    {
        EXAMPLE_LOG_WARN(TAG, "seq=%lu connect %s:%u failed: %s (0x%x)", seq, ip_str, server_port,
                         nx_example_status_str(status), status);
        (void)nx_tcp_client_socket_unbind(&g_client_socket);
        EXAMPLE_CHECK(nx_tcp_socket_delete(&g_client_socket));
        return status;
    }

    /* 申请 TCP 发送包并写入应用载荷；发送成功转移所有权，失败则由调用者释放。 */
    NX_PACKET *tx_pkt = NX_NULL;
    status = nx_packet_allocate(&g_pool, &tx_pkt, NX_TCP_PACKET, example_ms_to_ticks(1000u));
    if (status == NX_SUCCESS)
    {
        status = nx_packet_data_append(tx_pkt, g_message, (ULONG)(sizeof(g_message) - 1u), &g_pool,
                                       example_ms_to_ticks(1000u));
        if (status == NX_SUCCESS)
        {
            status = nx_tcp_socket_send(&g_client_socket, tx_pkt, example_ms_to_ticks(2000u));
        }
        if (status != NX_SUCCESS)
        {
            EXAMPLE_CHECK(nx_packet_release(tx_pkt));
        }
    }

    if (status == NX_SUCCESS)
    {
        status = receive_echo(seq);
    }

    /* 优雅四次挥手断开，再解绑并删除套接字，防止半开残留。 */
    (void)nx_tcp_socket_disconnect(&g_client_socket, example_ms_to_ticks(1000u));
    (void)nx_tcp_client_socket_unbind(&g_client_socket);
    EXAMPLE_CHECK(nx_tcp_socket_delete(&g_client_socket));
    return status;
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "tcp_cli_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "tcp_cli_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_tcp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    ULONG seq = 0u;
    for (;;)
    {
        ULONG link_up = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &link_up);
        if (link_up != NX_FALSE)
        {
            ++seq;
            (void)tcp_client_roundtrip(NX_EX_PEER_IP, TCP_CLIENT_SERVER_PORT, seq);
            example_platform_heartbeat(seq);
        }

        for (UINT i = 0u; i < 100u; ++i)
        {
            (void)nx_example_link_poll(&g_ip, NULL);
            (void)tx_thread_sleep(example_ms_to_ticks(20u));
        }
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_tcp_cli", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
