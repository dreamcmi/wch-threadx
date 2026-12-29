/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo DNS Client 示例：添加 DNS 服务器并执行 IPv4 域名解析（A 记录查询）。
 */
#include "nx_example_common.h"
#include "nxd_dns.h"

#define TAG "NX_DNS"

#ifndef DNS_SERVER_PRIMARY_IP
#define DNS_SERVER_PRIMARY_IP NX_EX_GATEWAY_IP
#endif
#ifndef DNS_SERVER_SECONDARY_IP
#define DNS_SERVER_SECONDARY_IP IP_ADDRESS(8u, 8u, 8u, 8u)
#endif
#ifndef DNS_QUERY_HOSTNAME
#define DNS_QUERY_HOSTNAME "example.com"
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
static NX_DNS g_dns;

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char srv_str[20];
    char res_str[20];

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "dns_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "dns_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_ip_gateway_address_set(&g_ip, NX_EX_GATEWAY_IP));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_udp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    /* 1. 创建 DNS Client 并绑定用户包池（cmake/netx-addons.cmake 启用了 USER_CREATE_PACKET_POOL）。
     */
    EXAMPLE_CHECK(nx_dns_create(&g_dns, &g_ip, (UCHAR *)"wch_dns_cli"));
#ifdef NX_DNS_CLIENT_USER_CREATE_PACKET_POOL
    EXAMPLE_CHECK(nx_dns_packet_pool_set(&g_dns, &g_pool));
#endif

    /* 2. 添加主/备 DNS 服务器地址并校验服务器列表数量。 */
    EXAMPLE_CHECK(nx_dns_server_add(&g_dns, DNS_SERVER_PRIMARY_IP));
    if (DNS_SERVER_SECONDARY_IP != DNS_SERVER_PRIMARY_IP)
    {
        EXAMPLE_CHECK(nx_dns_server_add(&g_dns, DNS_SERVER_SECONDARY_IP));
    }

    UINT srv_count = 0u;
    EXAMPLE_CHECK(nx_dns_get_serverlist_size(&g_dns, &srv_count));
    nx_example_format_ipv4(DNS_SERVER_PRIMARY_IP, srv_str, sizeof(srv_str));
    EXAMPLE_LOG_INFO(TAG, "DNS client ready: servers=%u primary=%s host=%s", srv_count, srv_str,
                     DNS_QUERY_HOSTNAME);

    ULONG query_round = 0u;
    for (;;)
    {
        ULONG link_up = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &link_up);

        if (link_up != NX_FALSE)
        {
            ++query_round;
            NXD_ADDRESS resolved;
            memset(&resolved, 0, sizeof(resolved));

            /* 3. 使用 NetX Duo 统一接口 nxd_dns_host_by_name_get() 解析 IPv4 A 记录。 */
            UINT status = nxd_dns_host_by_name_get(&g_dns, (UCHAR *)DNS_QUERY_HOSTNAME, &resolved,
                                                   example_ms_to_ticks(3000u), NX_IP_VERSION_V4);
            if (status == NX_SUCCESS && resolved.nxd_ip_version == NX_IP_VERSION_V4)
            {
                nx_example_format_ipv4(resolved.nxd_ip_address.v4, res_str, sizeof(res_str));
                EXAMPLE_LOG_INFO(TAG, "round=%lu resolved %s -> %s", query_round,
                                 DNS_QUERY_HOSTNAME, res_str);
            }
            else
            {
                EXAMPLE_LOG_WARN(TAG, "round=%lu resolve %s failed (status=0x%x)", query_round,
                                 DNS_QUERY_HOSTNAME, status);
            }
            example_platform_heartbeat(query_round);
        }

        for (UINT i = 0u; i < 150u; ++i)
        {
            (void)nx_example_link_poll(&g_ip, NULL);
            (void)tx_thread_sleep(example_ms_to_ticks(20u));
        }
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_dns", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
