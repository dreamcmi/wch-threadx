/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo DHCP Client 示例：动态获取 IPv4 地址、子网掩码、默认网关与 DNS 服务器。
 */
#include "nx_example_common.h"
#include "nxd_dhcp_client.h"

#define TAG "NX_DHCP_CLI"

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
static NX_DHCP g_dhcp_client;

static volatile UCHAR g_last_dhcp_state = NX_DHCP_STATE_NOT_STARTED;
static volatile ULONG g_state_changes = 0u;

/** @brief 将 DHCP 状态枚举转换为简短可读字符串。 */
static const char *dhcp_state_str(UCHAR state)
{
    switch (state)
    {
    case NX_DHCP_STATE_INIT:
        return "INIT";
    case NX_DHCP_STATE_SELECTING:
        return "SELECTING";
    case NX_DHCP_STATE_REQUESTING:
        return "REQUESTING";
    case NX_DHCP_STATE_BOUND:
        return "BOUND";
    case NX_DHCP_STATE_RENEWING:
        return "RENEWING";
    case NX_DHCP_STATE_REBINDING:
        return "REBINDING";
    default:
        return "OTHER";
    }
}

/** @brief DHCP 状态变化回调：仅记录状态号，避免在 DHCP 内部线程做耗时输出。 */
static VOID dhcp_state_change_cb(NX_DHCP *dhcp_ptr, UCHAR new_state)
{
    EXAMPLE_UNUSED(dhcp_ptr);
    g_last_dhcp_state = new_state;
    ++g_state_changes;
}

/** @brief 读取并打印已分配的 IPv4、掩码、网关、DHCP 服务端及可选 DNS 地址。 */
static void log_dhcp_lease_info(void)
{
    ULONG ip_addr = 0u;
    ULONG mask = 0u;
    ULONG gw = 0u;
    ULONG srv = 0u;
    char ip_str[20];
    char mask_str[20];
    char gw_str[20];
    char srv_str[20];

    EXAMPLE_CHECK(nx_ip_address_get(&g_ip, &ip_addr, &mask));
    (void)nx_ip_gateway_address_get(&g_ip, &gw);
    (void)nx_dhcp_server_address_get(&g_dhcp_client, &srv);

    nx_example_format_ipv4(ip_addr, ip_str, sizeof(ip_str));
    nx_example_format_ipv4(mask, mask_str, sizeof(mask_str));
    nx_example_format_ipv4(gw, gw_str, sizeof(gw_str));
    nx_example_format_ipv4(srv, srv_str, sizeof(srv_str));
    EXAMPLE_LOG_INFO(TAG, "BOUND ip=%s mask=%s gw=%s server=%s", ip_str, mask_str, gw_str, srv_str);

    /* NetX Duo 将选项 6 按主机字节序写入 ULONG 数组，直接使用首个地址。 */
    ULONG dns_opt[4];
    UINT dns_size = sizeof(dns_opt);
    if (nx_dhcp_user_option_retrieve(&g_dhcp_client, NX_DHCP_OPTION_DNS_SVR, (UCHAR *)dns_opt,
                                     &dns_size) == NX_SUCCESS &&
        dns_size >= sizeof(dns_opt[0]) && dns_size % sizeof(dns_opt[0]) == 0u)
    {
        char dns_str[20];
        nx_example_format_ipv4(dns_opt[0], dns_str, sizeof(dns_str));
        EXAMPLE_LOG_INFO(TAG, "DHCP DNS server=%s (opt_bytes=%u)", dns_str, dns_size);
    }
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "dhcp_cli_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));

    /* 使用 DHCP 时，IP 实例初始地址和掩码必须设为 0.0.0.0。 */
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "dhcp_cli_ip", 0u, 0u, &g_pool, nx_example_driver_entry,
                               g_ip_stack, sizeof(g_ip_stack), NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_udp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    /* 创建 DHCP Client 并绑定用户主包池（cmake/netx-addons.cmake 启用了 USER_CREATE_PACKET_POOL）。
     */
    EXAMPLE_CHECK(nx_dhcp_create(&g_dhcp_client, &g_ip, "wch-dhcp-cli"));
#ifdef NX_DHCP_CLIENT_USER_CREATE_PACKET_POOL
    EXAMPLE_CHECK(nx_dhcp_packet_pool_set(&g_dhcp_client, &g_pool));
#endif
    EXAMPLE_CHECK(nx_dhcp_state_change_notify(&g_dhcp_client, dhcp_state_change_cb));
    EXAMPLE_CHECK(nx_dhcp_start(&g_dhcp_client));
    EXAMPLE_LOG_INFO(TAG, "DHCP client started, waiting for IPv4 lease...");

    ULONG logged_bound_change = 0u;
    ULONG prev_changes = 0u;
    ULONG cycle = 0u;

    for (;;)
    {
        (void)nx_example_link_poll(&g_ip, NULL);

        /* 同时读取状态和变更序号。即使一次轮询期间已经完成续租，也能识别新的 BOUND。 */
        TX_INTERRUPT_SAVE_AREA
        TX_DISABLE
        ULONG changes = g_state_changes;
        UCHAR state = g_last_dhcp_state;
        TX_RESTORE
        if (changes != prev_changes)
        {
            prev_changes = changes;
            EXAMPLE_LOG_INFO(TAG, "DHCP state -> %s (%u)", dhcp_state_str(state), (unsigned)state);
        }

        /* RENEWING 和 REBINDING 期间旧地址仍有效，不能据此认定已收到新的 ACK。 */
        ULONG actual = 0u;
        if (state == NX_DHCP_STATE_BOUND && changes != logged_bound_change &&
            nx_ip_status_check(&g_ip, NX_IP_ADDRESS_RESOLVED, &actual, NX_NO_WAIT) == NX_SUCCESS &&
            (actual & NX_IP_ADDRESS_RESOLVED) != 0u && changes == g_state_changes)
        {
            logged_bound_change = changes;
            log_dhcp_lease_info();
        }

        ++cycle;
        example_platform_heartbeat(cycle);
        (void)tx_thread_sleep(example_ms_to_ticks(50u));
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_dhcp_cli", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
