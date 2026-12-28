/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_service.c
 * @brief H417 V5F 的 NetX Duo 服务运行环境，独立维护链路、包池和 AMP 心跳。
 */
#include "../example.h"
#include "platform.h"
#include "netx_service.h"
#ifdef WCH_NETX_MDNS
#include "nxd_mdns.h"
#endif

#ifdef WCH_NETX_DHCP
#define WCH_NETX_ADDRESS 0u
#define WCH_NETX_MASK 0u
#endif
#ifndef WCH_NETX_ADDRESS
#define WCH_NETX_ADDRESS IP_ADDRESS(169, 254, 41, 7)
#endif
#ifndef WCH_NETX_MASK
#define WCH_NETX_MASK IP_ADDRESS(255, 255, 0, 0)
#endif

static NX_PACKET_POOL pool, control_pool;
static NX_IP ip;
static NX_ARP arp_cache[8];
static TX_THREAD manager, worker;
#ifndef WCH_NETX_SERVICE_STACK
#define WCH_NETX_SERVICE_STACK 16384
#endif
static _Alignas(16) UCHAR manager_stack[3072], ip_stack[4096],
    service_stack[WCH_NETX_SERVICE_STACK];
static _Alignas(16) WCH_NETX_DMA UCHAR packets[40 * (sizeof(NX_PACKET) + WCH_NETX_PAYLOAD)];
/* 双栈下 NX_IP_PACKET 按 IPv6 预留，SYN 的 TCP 选项和尾余量也要放得下。 */
enum
{
    CONTROL_BYTES = NX_IP_PACKET + 64
};
static _Alignas(16) UCHAR controls[8 * (sizeof(NX_PACKET) + CONTROL_BYTES)];
static volatile UINT link_up;
static const char *volatile last_event;
static volatile ULONG last_value;

UINT netx_service_link_up(void)
{
    return link_up;
}

void netx_service_log(const char *event, ULONG value)
{
    last_event = event;
    last_value = value;
    wch_log(event, value);
}

/** @brief 应用层的连接、重试和计算不能阻塞 PHY 轮询或 AMP 心跳。 */
static void service_entry(ULONG input)
{
    (void)input;
#ifdef WCH_NETX_MDNS
    /* 主机名与演示证书的 DNS SAN 一致。mDNS 在 IP 实例生命周期内只需注册一次。 */
    static NX_MDNS mdns;
    static _Alignas(16) UCHAR mdns_stack[6144];
    static _Alignas(4) UCHAR mdns_local_cache[2048], mdns_peer_cache[4096];
    while (!link_up)
        example_check(tx_thread_sleep(TX_TIMER_TICKS_PER_SECOND / 10));
    example_check(nx_mdns_create(&mdns, &ip, &pool, 7, mdns_stack, sizeof(mdns_stack),
                                 (UCHAR *)"h417", mdns_local_cache, sizeof(mdns_local_cache),
                                 mdns_peer_cache, sizeof(mdns_peer_cache), NX_NULL));
    example_check(nx_mdns_enable(&mdns, 0));
#endif
    for (;;)
    {
        if (link_up)
            netx_service(&ip, &pool);
        example_check(tx_thread_sleep(TX_TIMER_TICKS_PER_SECOND));
    }
}

/** @brief 初始化主包池和 TCP 控制包池，之后每 10 ms 由驱动串行推进链路状态。 */
static void manager_entry(ULONG input)
{
    (void)input;
    example_check(tx_thread_sleep(TX_TIMER_TICKS_PER_SECOND / 10));
    example_check(
        nx_packet_pool_create(&pool, "packets", WCH_NETX_PAYLOAD, packets, sizeof(packets)));
    example_check(nx_packet_pool_low_watermark_set(&pool, 2));
    example_check(
        nx_packet_pool_create(&control_pool, "control", CONTROL_BYTES, controls, sizeof(controls)));
    example_check(nx_ip_create(&ip, "H417", WCH_NETX_ADDRESS, WCH_NETX_MASK, &pool, wch_netx_driver,
                               ip_stack, sizeof(ip_stack), 3));
    example_check(nx_ip_auxiliary_packet_pool_set(&ip, &control_pool));
    example_check(nx_arp_enable(&ip, arp_cache, sizeof(arp_cache)));
#ifdef FEATURE_NX_IPV6
    example_check(nxd_ipv6_enable(&ip));
    example_check(nxd_icmp_enable(&ip));
    example_check(nxd_ipv6_address_set(&ip, 0, NX_NULL, 10, NX_NULL));
#ifdef WCH_NETX_DHCPV6
    example_check(nx_igmp_enable(&ip));
#else
    NXD_ADDRESS address = {.nxd_ip_version = NX_IP_VERSION_V6,
                           .nxd_ip_address.v6 = {0xfd000041, 0, 0, 7}};
    example_check(nxd_ipv6_address_set(&ip, 0, &address, 64, NX_NULL));
#endif
#else
    example_check(nx_icmp_enable(&ip));
#endif
    example_check(nx_udp_enable(&ip));
    example_check(nx_tcp_enable(&ip));
    example_check(tx_thread_create(&worker, "service", service_entry, 0, service_stack,
                                   sizeof(service_stack), 5, 5, TX_NO_TIME_SLICE, TX_AUTO_START));
    for (;;)
    {
        ULONG link;
        example_check(nx_ip_driver_direct_command(&ip, WCH_NETX_POLL, &link));
        if (link_up != link)
        {
            link_up = link;
            netx_service_log("eth link", link);
        }
#ifdef WCH_AMP
        (void)amp_poll();
#endif
        example_check(tx_thread_sleep(TX_TIMER_TICKS_PER_SECOND / 100));
    }
}

/** @brief 注册栈错误通知并创建网络管理线程。
 *  @param first_unused_memory 本示例使用静态内存，未使用此参数。
 */
void tx_application_define(void *first_unused_memory)
{
    (void)first_unused_memory;
    example_init();
    nx_system_initialize();
    example_check(tx_thread_create(&manager, "netx", manager_entry, 0, manager_stack,
                                   sizeof(manager_stack), 4, 4, TX_NO_TIME_SLICE, TX_AUTO_START));
}
