/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo UDP Server 示例：监听固定端口、提取对端 IP/端口并零拷贝回显数据报。
 */
#include "nx_example_common.h"

#define TAG "NX_UDP_SRV"

#ifndef UDP_SERVER_PORT
#define UDP_SERVER_PORT 5007u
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
static NX_UDP_SOCKET g_udp_socket;

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char local_str[20];
    char peer_str[20];

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "udp_srv_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "udp_srv_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_udp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    EXAMPLE_CHECK(nx_udp_socket_create(&g_ip, &g_udp_socket, "udp_echo_srv", NX_IP_NORMAL,
                                       NX_DONT_FRAGMENT, NX_IP_TIME_TO_LIVE, 8u));
    EXAMPLE_CHECK(nx_udp_socket_bind(&g_udp_socket, UDP_SERVER_PORT, example_ms_to_ticks(1000u)));

    nx_example_format_ipv4(NX_EX_LOCAL_IP, local_str, sizeof(local_str));
    EXAMPLE_LOG_INFO(TAG, "UDP echo server bound to %s:%u", local_str, UDP_SERVER_PORT);

    ULONG rx_count = 0u;
    for (;;)
    {
        (void)nx_example_link_poll(&g_ip, NULL);

        NX_PACKET *pkt = NX_NULL;
        UINT rx_rc = nx_udp_socket_receive(&g_udp_socket, &pkt, example_ms_to_ticks(50u));
        if (rx_rc == NX_NO_PACKET)
        {
            example_platform_heartbeat(rx_count);
            continue;
        }
        if (rx_rc != NX_SUCCESS || pkt == NX_NULL)
        {
            continue;
        }

        ULONG peer_ip = 0u;
        UINT peer_port = 0u;
        ULONG pkt_len = pkt->nx_packet_length;
        UINT ext_rc = nx_udp_source_extract(pkt, &peer_ip, &peer_port);

        /* 直接复用接收到的 NX_PACKET 原路回显，避免多余内存拷贝；失败时须释放。 */
        if (ext_rc == NX_SUCCESS &&
            nx_udp_socket_send(&g_udp_socket, pkt, peer_ip, peer_port) == NX_SUCCESS)
        {
            ++rx_count;
            nx_example_format_ipv4(peer_ip, peer_str, sizeof(peer_str));
            EXAMPLE_LOG_INFO(TAG, "echo #%lu -> %s:%u (%lu B)", rx_count, peer_str, peer_port,
                             pkt_len);
            example_platform_heartbeat(rx_count);
        }
        else
        {
            EXAMPLE_CHECK(nx_packet_release(pkt));
            EXAMPLE_LOG_WARN(TAG, "failed to echo packet (%lu B)", pkt_len);
        }
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_udp_srv", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
