/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo UDP Client 示例：绑定端口、发送 UDP 数据报并超时等待服务端应答。
 */
#include "nx_example_common.h"

#define TAG "NX_UDP_CLI"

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
    char peer_str[20];
    char src_str[20];

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "udp_cli_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "udp_cli_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_udp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    EXAMPLE_CHECK(nx_udp_socket_create(&g_ip, &g_udp_socket, "udp_cli", NX_IP_NORMAL,
                                       NX_DONT_FRAGMENT, NX_IP_TIME_TO_LIVE, 4u));
    EXAMPLE_CHECK(nx_udp_socket_bind(&g_udp_socket, NX_ANY_PORT, example_ms_to_ticks(1000u)));

    UINT local_port = 0u;
    EXAMPLE_CHECK(nx_udp_socket_port_get(&g_udp_socket, &local_port));
    nx_example_format_ipv4(NX_EX_PEER_IP, peer_str, sizeof(peer_str));
    EXAMPLE_LOG_INFO(TAG, "bound local UDP port=%u, target=%s:%u", local_port, peer_str,
                     UDP_SERVER_PORT);

    ULONG seq = 0u;
    for (;;)
    {
        ULONG link_up = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &link_up);

        if (link_up != NX_FALSE)
        {
            ++seq;
            NX_PACKET *tx_pkt = NX_NULL;
            UINT status =
                nx_packet_allocate(&g_pool, &tx_pkt, NX_UDP_PACKET, example_ms_to_ticks(500u));
            if (status == NX_SUCCESS)
            {
                static CHAR msg[] = "WCH-NetX-UDP-Client-Hello";
                status = nx_packet_data_append(tx_pkt, msg, (ULONG)(sizeof(msg) - 1u), &g_pool,
                                               example_ms_to_ticks(500u));
                if (status == NX_SUCCESS)
                {
                    status =
                        nx_udp_socket_send(&g_udp_socket, tx_pkt, NX_EX_PEER_IP, UDP_SERVER_PORT);
                }
                if (status != NX_SUCCESS)
                {
                    /* 发送失败时所有权仍归调用者，必须释放数据包。 */
                    EXAMPLE_CHECK(nx_packet_release(tx_pkt));
                    EXAMPLE_LOG_WARN(TAG, "seq=%lu send failed=%s", seq,
                                     nx_example_status_str(status));
                }
                else
                {
                    NX_PACKET *rx_pkt = NX_NULL;
                    UINT rx_rc =
                        nx_udp_socket_receive(&g_udp_socket, &rx_pkt, example_ms_to_ticks(1000u));
                    if (rx_rc == NX_SUCCESS && rx_pkt != NX_NULL)
                    {
                        ULONG src_ip = 0u;
                        UINT src_port = 0u;
                        CHAR buf[64];
                        ULONG copied = 0u;
                        ULONG copy_len = (rx_pkt->nx_packet_length < sizeof(buf) - 1u)
                                             ? rx_pkt->nx_packet_length
                                             : (ULONG)(sizeof(buf) - 1u);
                        (void)nx_udp_source_extract(rx_pkt, &src_ip, &src_port);
                        (void)nx_packet_data_extract_offset(rx_pkt, 0u, buf, copy_len, &copied);
                        buf[copied] = '\0';
                        EXAMPLE_CHECK(nx_packet_release(rx_pkt));

                        nx_example_format_ipv4(src_ip, src_str, sizeof(src_str));
                        EXAMPLE_LOG_INFO(TAG, "seq=%lu rx from %s:%u (%lu B): %s", seq, src_str,
                                         src_port, copied, buf);
                    }
                    else
                    {
                        EXAMPLE_LOG_WARN(TAG, "seq=%lu no reply (%s)", seq,
                                         nx_example_status_str(rx_rc));
                    }
                }
            }
            example_platform_heartbeat(seq);
        }

        for (UINT i = 0u; i < 50u; ++i)
        {
            (void)nx_example_link_poll(&g_ip, NULL);
            (void)tx_thread_sleep(example_ms_to_ticks(20u));
        }
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_udp_cli", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
