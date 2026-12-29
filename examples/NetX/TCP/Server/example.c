/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo TCP Server 示例：监听端口、接受连接、零拷贝回显以及 unaccept/relisten 循环。
 */
#include "nx_example_common.h"

#define TAG "NX_TCP_SRV"

#ifndef TCP_SERVER_PORT
#define TCP_SERVER_PORT 5007u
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
static NX_TCP_SOCKET g_server_socket;

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char ip_str[20];
    char peer_str[20];

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "tcp_srv_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "tcp_srv_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_tcp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    EXAMPLE_CHECK(nx_tcp_socket_create(&g_ip, &g_server_socket, "tcp_echo_srv", NX_IP_NORMAL,
                                       NX_DONT_FRAGMENT, NX_IP_TIME_TO_LIVE, NX_EX_TCP_WINDOW,
                                       NX_NULL, NX_NULL));
    EXAMPLE_CHECK(
        nx_tcp_server_socket_listen(&g_ip, TCP_SERVER_PORT, &g_server_socket, 4u, NX_NULL));

    nx_example_format_ipv4(NX_EX_LOCAL_IP, ip_str, sizeof(ip_str));
    EXAMPLE_LOG_INFO(TAG, "TCP echo server listening on %s:%u", ip_str, TCP_SERVER_PORT);

    ULONG sessions = 0u;
    ULONG echoed_bytes = 0u;

    for (;;)
    {
        (void)nx_example_link_poll(&g_ip, NULL);

        /* 使用有界等待，确保无连接时也能周期推进 PHY 链路轮询与心跳。 */
        UINT status = nx_tcp_server_socket_accept(&g_server_socket, example_ms_to_ticks(200u));
        if (status == NX_NO_PACKET || status == NX_NOT_CONNECTED)
        {
            example_platform_heartbeat(sessions);
            continue;
        }
        if (status != NX_SUCCESS)
        {
            EXAMPLE_LOG_WARN(TAG, "accept status=%s (0x%x)", nx_example_status_str(status), status);
        }
        else
        {
            ULONG peer_ip = 0u;
            ULONG peer_port = 0u;
            (void)nx_tcp_socket_peer_info_get(&g_server_socket, &peer_ip, &peer_port);
            nx_example_format_ipv4(peer_ip, peer_str, sizeof(peer_str));
            ++sessions;
            EXAMPLE_LOG_INFO(TAG, "session #%lu accepted from %s:%lu", sessions, peer_str,
                             peer_port);

            /* 零拷贝回显循环：直接复用接收包调用 nx_tcp_socket_send()，仅在发送失败时释放。 */
            for (;;)
            {
                (void)nx_example_link_poll(&g_ip, NULL);
                NX_PACKET *pkt = NX_NULL;
                UINT rx_rc =
                    nx_tcp_socket_receive(&g_server_socket, &pkt, example_ms_to_ticks(1000u));
                if (rx_rc == NX_NO_PACKET)
                {
                    ULONG state = 0u;
                    (void)nx_tcp_socket_info_get(&g_server_socket, NULL, NULL, NULL, NULL, NULL,
                                                 NULL, NULL, &state, NULL, NULL, NULL);
                    if (state != NX_TCP_ESTABLISHED)
                    {
                        break;
                    }
                    continue;
                }
                if (rx_rc != NX_SUCCESS)
                {
                    break;
                }

                ULONG len = pkt->nx_packet_length;
                UINT tx_rc = nx_tcp_socket_send(&g_server_socket, pkt, example_ms_to_ticks(2000u));
                if (tx_rc != NX_SUCCESS)
                {
                    EXAMPLE_CHECK(nx_packet_release(pkt));
                    EXAMPLE_LOG_WARN(TAG, "send failed=%s, closing session",
                                     nx_example_status_str(tx_rc));
                    break;
                }
                echoed_bytes += len;
                example_platform_heartbeat(echoed_bytes);
            }
            EXAMPLE_LOG_INFO(TAG, "session #%lu closed, total_echo=%lu B", sessions, echoed_bytes);
        }

        /* 服务端循环标准三步：disconnect -> unaccept -> relisten。 */
        (void)nx_tcp_socket_disconnect(&g_server_socket, example_ms_to_ticks(1000u));
        EXAMPLE_CHECK(nx_tcp_server_socket_unaccept(&g_server_socket));
        UINT relisten_rc = nx_tcp_server_socket_relisten(&g_ip, TCP_SERVER_PORT, &g_server_socket);
        /* 若队列中已有新的待处理 SYN，relisten 会返回 NX_CONNECTION_PENDING，属于正常情况。 */
        if (relisten_rc != NX_SUCCESS && relisten_rc != NX_CONNECTION_PENDING)
        {
            EXAMPLE_CHECK(relisten_rc);
        }
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_tcp_srv", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
