/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo UDP 广播发送与接收示例（同时演示受限广播 255.255.255.255 与子网定向广播）。
 */
#include "nx_example_common.h"

#define TAG "NX_UDP_BCAST"

#define BCAST_PORT 5010u
#define LIMITED_BCAST_IP IP_ADDRESS(255u, 255u, 255u, 255u)
#define SUBNET_BCAST_IP ((NX_EX_LOCAL_IP & NX_EX_SUBNET_MASK) | (~NX_EX_SUBNET_MASK))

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
static NX_UDP_SOCKET g_bcast_socket;

/** @brief 发送一条 UDP 广播报文到指定广播地址，并严格遵守数据包所有权。 */
static UINT send_broadcast(ULONG dst_ip, const CHAR *text)
{
    NX_PACKET *pkt = NX_NULL;
    UINT status = nx_packet_allocate(&g_pool, &pkt, NX_UDP_PACKET, example_ms_to_ticks(500u));
    if (status != NX_SUCCESS)
    {
        return status;
    }

    status = nx_packet_data_append(pkt, (VOID *)(uintptr_t)text, (ULONG)strlen(text), &g_pool,
                                   example_ms_to_ticks(500u));
    if (status == NX_SUCCESS)
    {
        status = nx_udp_socket_send(&g_bcast_socket, pkt, dst_ip, BCAST_PORT);
    }
    if (status != NX_SUCCESS)
    {
        EXAMPLE_CHECK(nx_packet_release(pkt));
    }
    return status;
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char subnet_str[20];
    char src_str[20];

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "bcast_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "bcast_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_udp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    EXAMPLE_CHECK(nx_udp_socket_create(&g_ip, &g_bcast_socket, "udp_bcast", NX_IP_NORMAL,
                                       NX_DONT_FRAGMENT, NX_IP_TIME_TO_LIVE, 6u));
    EXAMPLE_CHECK(nx_udp_socket_bind(&g_bcast_socket, BCAST_PORT, example_ms_to_ticks(1000u)));

    nx_example_format_ipv4(SUBNET_BCAST_IP, subnet_str, sizeof(subnet_str));
    EXAMPLE_LOG_INFO(TAG, "UDP broadcast ready on port %u (subnet=%s)", BCAST_PORT, subnet_str);

    ULONG seq = 0u;
    ULONG rx_total = 0u;
    ULONG last_tx_tick = tx_time_get();

    for (;;)
    {
        ULONG link_up = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &link_up);

        /* 每 2 秒交替发送一次受限广播（255.255.255.255）和子网定向广播（192.168.41.255）。 */
        if (link_up != NX_FALSE &&
            example_timeout_expired(last_tx_tick, tx_time_get(), example_ms_to_ticks(2000u)))
        {
            last_tx_tick = tx_time_get();
            ++seq;
            ULONG dst = ((seq & 1u) != 0u) ? LIMITED_BCAST_IP : SUBNET_BCAST_IP;
            const CHAR *msg = ((seq & 1u) != 0u) ? "WCH-DISCOVERY-LIMITED" : "WCH-DISCOVERY-SUBNET";
            UINT tx_rc = send_broadcast(dst, msg);
            char dst_str[20];
            nx_example_format_ipv4(dst, dst_str, sizeof(dst_str));
            EXAMPLE_LOG_INFO(TAG, "tx #%lu -> %s:%u (%s)", seq, dst_str, BCAST_PORT,
                             nx_example_status_str(tx_rc));
            example_platform_heartbeat(seq);
        }

        /* 监听局域网中发往 BCAST_PORT 的广播发现包。 */
        NX_PACKET *rx_pkt = NX_NULL;
        if (nx_udp_socket_receive(&g_bcast_socket, &rx_pkt, example_ms_to_ticks(50u)) ==
                NX_SUCCESS &&
            rx_pkt != NX_NULL)
        {
            ULONG src_ip = 0u;
            UINT src_port = 0u;
            CHAR buf[64];
            ULONG copied = 0u;
            ULONG take = (rx_pkt->nx_packet_length < sizeof(buf) - 1u) ? rx_pkt->nx_packet_length
                                                                       : (ULONG)(sizeof(buf) - 1u);
            (void)nx_udp_source_extract(rx_pkt, &src_ip, &src_port);
            (void)nx_packet_data_extract_offset(rx_pkt, 0u, buf, take, &copied);
            buf[copied] = '\0';
            EXAMPLE_CHECK(nx_packet_release(rx_pkt));

            ++rx_total;
            nx_example_format_ipv4(src_ip, src_str, sizeof(src_str));
            EXAMPLE_LOG_INFO(TAG, "rx bcast #%lu from %s:%u: %s", rx_total, src_str, src_port, buf);
        }
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_udp_bcast", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
