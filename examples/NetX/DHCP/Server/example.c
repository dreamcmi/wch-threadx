/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo DHCP Server 示例：配置可分配地址池、网络参数并响应局域网客户端租约请求。
 */
#include "nx_example_common.h"
#include "nxd_dhcp_server.h"

#define TAG "NX_DHCP_SRV"

#define DHCP_POOL_START_IP IP_ADDRESS(192u, 168u, 41u, 100u)
#define DHCP_POOL_END_IP IP_ADDRESS(192u, 168u, 41u, 115u)

#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 32)
#define DHCP_SRV_STACK_SIZE 1536u
#else
#define DHCP_SRV_STACK_SIZE 3072u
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

static NX_DHCP_SERVER g_dhcp_server;
static EXAMPLE_STACK_ALIGN UCHAR g_dhcp_srv_stack[DHCP_SRV_STACK_SIZE];

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char start_str[20];
    char end_str[20];
    char srv_str[20];

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "dhcp_srv_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "dhcp_srv_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_udp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    /* 1. 创建 DHCP Server 实例（绑定 UDP 67 端口）。 */
    EXAMPLE_CHECK(nx_dhcp_server_create(&g_dhcp_server, &g_ip, g_dhcp_srv_stack,
                                        sizeof(g_dhcp_srv_stack), "wch_dhcp_srv", &g_pool));

    /* 2. 配置接口 0 的可分配 IPv4 地址段。 */
    UINT added = 0u;
    EXAMPLE_CHECK(nx_dhcp_create_server_ip_address_list(&g_dhcp_server, 0u, DHCP_POOL_START_IP,
                                                        DHCP_POOL_END_IP, &added));
    EXAMPLE_ASSERT(added > 0u);

    /* 3. 配置分发给客户端的子网掩码、默认网关和 DNS 服务器选项。 */
    EXAMPLE_CHECK(nx_dhcp_set_interface_network_parameters(&g_dhcp_server, 0u, NX_EX_SUBNET_MASK,
                                                           NX_EX_LOCAL_IP, NX_EX_LOCAL_IP));

    /* 4. 启动 DHCP Server。 */
    EXAMPLE_CHECK(nx_dhcp_server_start(&g_dhcp_server));

    nx_example_format_ipv4(NX_EX_LOCAL_IP, srv_str, sizeof(srv_str));
    nx_example_format_ipv4(DHCP_POOL_START_IP, start_str, sizeof(start_str));
    nx_example_format_ipv4(DHCP_POOL_END_IP, end_str, sizeof(end_str));
    EXAMPLE_LOG_INFO(TAG, "DHCP server %s started, pool=%s..%s (%u addrs)", srv_str, start_str,
                     end_str, added);

    ULONG cycle = 0u;
    for (;;)
    {
        (void)nx_example_link_poll(&g_ip, NULL);
        ++cycle;
        example_platform_heartbeat(cycle);
        if ((cycle % 100u) == 0u)
        {
            EXAMPLE_LOG_INFO(
                TAG, "clients=%u discover=%lu req=%lu release=%lu",
                g_dhcp_server.nx_dhcp_number_clients, g_dhcp_server.nx_dhcp_discoveries_received,
                g_dhcp_server.nx_dhcp_requests_received, g_dhcp_server.nx_dhcp_releases_received);
        }
        (void)tx_thread_sleep(example_ms_to_ticks(20u));
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_dhcp_srv", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
