/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo 协议栈初始化、IP 实例创建与静态 IPv4 地址配置示例。
 */
#include "nx_example_common.h"

#define TAG "NX_INIT_V4"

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

/** @brief 初始化静态 IPv4 网络实例，查询接口信息并周期输出统计计数。 */
static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char ip_str[20];
    char mask_str[20];
    char gw_str[20];
    char mac_str[20];

    /* 1. 创建主数据包池：真实 WCH ETH 模式下缓冲位于 DMA 可访问区。 */
    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "main_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));

    /* 2. 创建 IP 实例并绑定静态 IPv4 地址与子网掩码。 */
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "wch_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));

    /* 3. 在 WCH ETH 模式下配置低水位线与辅助控制包池；RAM 驱动下自动跳过。 */
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));

    /* 4. 配置默认网关并启用 ARP 与 ICMP（允许对端 Ping 验证连通性）。 */
    EXAMPLE_CHECK(nx_ip_gateway_address_set(&g_ip, NX_EX_GATEWAY_IP));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));

    /* 5. 回读 IP、掩码、网关、MTU 与 MAC 地址并输出。 */
    ULONG ip_addr = 0u;
    ULONG mask = 0u;
    ULONG gateway = 0u;
    CHAR *if_name = NX_NULL;
    ULONG mtu = 0u;
    ULONG mac_msw = 0u;
    ULONG mac_lsw = 0u;

    EXAMPLE_CHECK(nx_ip_address_get(&g_ip, &ip_addr, &mask));
    EXAMPLE_CHECK(nx_ip_gateway_address_get(&g_ip, &gateway));
    EXAMPLE_CHECK(
        nx_ip_interface_info_get(&g_ip, 0u, &if_name, &ip_addr, &mask, &mtu, &mac_msw, &mac_lsw));

    nx_example_format_ipv4(ip_addr, ip_str, sizeof(ip_str));
    nx_example_format_ipv4(mask, mask_str, sizeof(mask_str));
    nx_example_format_ipv4(gateway, gw_str, sizeof(gw_str));
    nx_example_format_mac(mac_msw, mac_lsw, mac_str, sizeof(mac_str));

    EXAMPLE_LOG_INFO(TAG, "driver=%s if=%s mtu=%lu", NX_EXAMPLE_DRIVER_NAME,
                     if_name ? if_name : "eth0", mtu);
    EXAMPLE_LOG_INFO(TAG, "ip=%s mask=%s gw=%s mac=%s", ip_str, mask_str, gw_str, mac_str);

    /* 6. 等待链路就绪后周期轮询 PHY 状态并汇报 IP 统计计数。 */
    UINT link_rc = nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));
    EXAMPLE_LOG_INFO(TAG, "initial link wait=%s (0x%x)", nx_example_status_str(link_rc), link_rc);

    ULONG cycle = 0u;
    for (;;)
    {
        ULONG link_up = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &link_up);

        ULONG tx_pkts = 0u;
        ULONG tx_bytes = 0u;
        ULONG rx_pkts = 0u;
        ULONG rx_bytes = 0u;
        ULONG invalid_pkts = 0u;
        ULONG rx_drop = 0u;
        ULONG csum_err = 0u;
        ULONG tx_drop = 0u;
        ULONG frag_tx = 0u;
        ULONG frag_rx = 0u;
        EXAMPLE_CHECK(nx_ip_info_get(&g_ip, &tx_pkts, &tx_bytes, &rx_pkts, &rx_bytes, &invalid_pkts,
                                     &rx_drop, &csum_err, &tx_drop, &frag_tx, &frag_rx));

        ++cycle;
        example_platform_heartbeat(cycle);
        if ((cycle % 100u) == 1u)
        {
            EXAMPLE_LOG_INFO(TAG, "link=%lu tx=%lu rx=%lu drop=%lu", link_up, tx_pkts, rx_pkts,
                             rx_drop + tx_drop);
        }
        (void)tx_thread_sleep(example_ms_to_ticks(10u));
    }
}

UINT example_init(void)
{
    /* 必须在创建任何 NetX 对象之前调用一次 nx_system_initialize()。 */
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_init_v4", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
