/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo UDP IGMP 组播示例：加入组播组、组播收发（含回环自测）与退出组播组。
 */
#include "nx_example_common.h"

#define TAG "NX_MCAST"

#define MCAST_GROUP_IP IP_ADDRESS(224u, 0u, 1u, 55u)
#define MCAST_PORT 5011u
#define MCAST_QUEUE_DEPTH 6u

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
static NX_UDP_SOCKET g_mcast_socket;
static ULONG g_loopback_count;
static ULONG g_remote_count;

/** @brief 每次最多取一轮队列容量，避免持续外部流量阻塞 PHY 轮询和定期发包。 */
static void drain_multicast(ULONG round)
{
    for (UINT i = 0u; i < MCAST_QUEUE_DEPTH; ++i)
    {
        NX_PACKET *packet = NX_NULL;
        UINT status = nx_udp_socket_receive(&g_mcast_socket, &packet, NX_NO_WAIT);
        if (status == NX_NO_PACKET)
        {
            break;
        }
        EXAMPLE_CHECK(status);

        ULONG source = 0u;
        UINT port = 0u;
        CHAR preview[64];
        ULONG copied = 0u;
        ULONG take = packet->nx_packet_length;
        if (take >= sizeof(preview))
        {
            take = sizeof(preview) - 1u;
        }
        status = nx_udp_source_extract(packet, &source, &port);
        if (status == NX_SUCCESS && take != 0u)
        {
            status = nx_packet_data_extract_offset(packet, 0u, preview, take, &copied);
        }
        EXAMPLE_CHECK(nx_packet_release(packet));
        if (status != NX_SUCCESS || copied != take)
        {
            EXAMPLE_LOG_WARN(TAG, "mcast data error rc=0x%x copied=%lu/%lu", status, copied, take);
            continue;
        }
        if (source == NX_EX_LOCAL_IP)
        {
            ++g_loopback_count;
        }
        else
        {
            ++g_remote_count;
        }
        char src_str[20];
        preview[copied] = '\0';
        nx_example_format_ipv4(source, src_str, sizeof(src_str));
        EXAMPLE_LOG_INFO(TAG, "round=%lu rx mcast from %s:%u: %s", round, src_str, port, preview);
    }
}

/** @brief 分开报告回环和外部流量，并观察接收积压、丢包和包池余量。 */
static void report_multicast(void)
{
    ULONG total = 0u;
    ULONG available = 0u;
    ULONG queued = 0u;
    ULONG dropped = 0u;
    EXAMPLE_CHECK(nx_packet_pool_info_get(&g_pool, &total, &available, NX_NULL, NX_NULL, NX_NULL));
    EXAMPLE_CHECK(nx_udp_socket_info_get(&g_mcast_socket, NX_NULL, NX_NULL, NX_NULL, NX_NULL,
                                         &queued, &dropped, NX_NULL));
    EXAMPLE_LOG_INFO(TAG, "loop=%lu remote=%lu queued=%lu dropped=%lu pool=%lu/%lu",
                     g_loopback_count, g_remote_count, queued, dropped, available, total);
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char group_str[20];

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "mcast_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "mcast_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_udp_enable(&g_ip));
    EXAMPLE_CHECK(nx_igmp_enable(&g_ip));

    /* 开启 IGMP 本地环回，便于单板离线或 RAM 驱动模式下同步验证组播发收闭环。 */
    EXAMPLE_CHECK(nx_igmp_loopback_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    EXAMPLE_CHECK(nx_udp_socket_create(&g_ip, &g_mcast_socket, "udp_mcast", NX_IP_NORMAL,
                                       NX_DONT_FRAGMENT, NX_IP_TIME_TO_LIVE, MCAST_QUEUE_DEPTH));
    EXAMPLE_CHECK(nx_udp_socket_bind(&g_mcast_socket, MCAST_PORT, example_ms_to_ticks(1000u)));

    /* 1. 加入组播组：底层同时发送 IGMP Membership Report 并配置网卡 MAC 组播过滤。 */
    EXAMPLE_CHECK(nx_igmp_multicast_join(&g_ip, MCAST_GROUP_IP));
    nx_example_format_ipv4(MCAST_GROUP_IP, group_str, sizeof(group_str));
    EXAMPLE_LOG_INFO(TAG, "joined multicast group %s:%u", group_str, MCAST_PORT);

    ULONG reports = 0u;
    ULONG queries = 0u;
    ULONG csum_err = 0u;
    ULONG joined_groups = 0u;
    EXAMPLE_CHECK(nx_igmp_info_get(&g_ip, &reports, &queries, &csum_err, &joined_groups));
    EXAMPLE_LOG_INFO(TAG, "igmp groups=%lu reports_sent=%lu", joined_groups, reports);

    /* 2. 演示周期发送组播报文并接收本机环回/局域网组播流量；每 5 轮演示一次离组再重新入组。 */
    ULONG round = 0u;
    for (;;)
    {
        ULONG link_up = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &link_up);

        if (link_up != NX_FALSE)
        {
            ++round;
            NX_PACKET *tx_pkt = NX_NULL;
            UINT status =
                nx_packet_allocate(&g_pool, &tx_pkt, NX_UDP_PACKET, example_ms_to_ticks(500u));
            if (status == NX_SUCCESS)
            {
                static CHAR msg[] = "WCH-NetX-Multicast-Data";
                status = nx_packet_data_append(tx_pkt, msg, (ULONG)(sizeof(msg) - 1u), &g_pool,
                                               example_ms_to_ticks(500u));
                if (status == NX_SUCCESS)
                {
                    status =
                        nx_udp_socket_send(&g_mcast_socket, tx_pkt, MCAST_GROUP_IP, MCAST_PORT);
                }
                if (status != NX_SUCCESS)
                {
                    EXAMPLE_CHECK(nx_packet_release(tx_pkt));
                }
            }

            if (status != NX_SUCCESS)
            {
                EXAMPLE_LOG_WARN(TAG, "round=%lu mcast send failed rc=0x%x", round, status);
            }

            example_platform_heartbeat(round);
        }

        for (UINT i = 0u; i < 50u; ++i)
        {
            (void)nx_example_link_poll(&g_ip, NULL);
            drain_multicast(round);
            (void)tx_thread_sleep(example_ms_to_ticks(20u));
        }

        if (link_up != NX_FALSE)
        {
            report_multicast();
            /* 每 5 轮演示完整离组与重新入组，验证 IGMP Leave 与 MAC 过滤清理流程。 */
            if ((round % 5u) == 0u)
            {
                EXAMPLE_CHECK(nx_igmp_multicast_leave(&g_ip, MCAST_GROUP_IP));
                EXAMPLE_CHECK(
                    nx_igmp_info_get(&g_ip, &reports, &queries, &csum_err, &joined_groups));
                EXAMPLE_LOG_INFO(TAG, "left group %s (active_groups=%lu)", group_str,
                                 joined_groups);

                EXAMPLE_CHECK(nx_igmp_multicast_join(&g_ip, MCAST_GROUP_IP));
                EXAMPLE_LOG_INFO(TAG, "re-joined group %s", group_str);
            }
        }
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_mcast", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
