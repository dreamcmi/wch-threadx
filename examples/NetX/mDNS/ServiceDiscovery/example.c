/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo mDNS 服务发布与局域网零配置发现示例（RFC 6762 / DNS-SD）。
 */
#include "nx_example_common.h"
#include "nxd_mdns.h"

#define TAG "NX_MDNS"

#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 32)
#define MDNS_STACK_SIZE 2048u
#define MDNS_LOCAL_CACHE_SIZE 1024u
#define MDNS_PEER_CACHE_SIZE 1024u
#else
#define MDNS_STACK_SIZE 4096u
#define MDNS_LOCAL_CACHE_SIZE 2048u
#define MDNS_PEER_CACHE_SIZE 4096u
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

static NX_MDNS g_mdns;
static EXAMPLE_STACK_ALIGN UCHAR g_mdns_stack[MDNS_STACK_SIZE];
static _Alignas(4) UCHAR g_mdns_local_cache[MDNS_LOCAL_CACHE_SIZE];
static _Alignas(4) UCHAR g_mdns_peer_cache[MDNS_PEER_CACHE_SIZE];
static NX_MDNS_SERVICE g_query_service;

static volatile ULONG g_probe_events = 0u;
static volatile ULONG g_peer_events = 0u;

/** @brief mDNS 主机名与本地服务探测结果回调（运行在 mDNS 线程上下文）。 */
static VOID mdns_probing_notify(NX_MDNS *mdns_ptr, UCHAR *name, UINT probing_state)
{
    EXAMPLE_UNUSED(mdns_ptr);
    ++g_probe_events;
    EXAMPLE_LOG_INFO(TAG, "probe state=%u name=%s", probing_state,
                     name ? (const char *)name : "(null)");
}

/** @brief 发现局域网对端服务新增、更新或下线时的异步通知回调。 */
static VOID mdns_service_change_notify(NX_MDNS *mdns_ptr, NX_MDNS_SERVICE *service_ptr, UINT state)
{
    EXAMPLE_UNUSED(mdns_ptr);
    ++g_peer_events;
    if (service_ptr != NX_NULL)
    {
        char ip_str[20];
        nx_example_format_ipv4(service_ptr->service_ipv4, ip_str, sizeof(ip_str));
        EXAMPLE_LOG_INFO(TAG, "peer service event=%u name=%s ip=%s port=%u", state,
                         service_ptr->service_name ? (const char *)service_ptr->service_name
                                                   : "(none)",
                         ip_str, (unsigned)service_ptr->service_port);
    }
}

/** @brief 按索引枚举 HTTP 服务缓存。本机发布和其他节点的记录均不能代替指定对端。 */
static void report_http_peers(ULONG round)
{
    UINT matched = NX_FALSE;
    char ip_str[20];
    for (UINT index = 0u;; ++index)
    {
        UINT status = nx_mdns_service_lookup(&g_mdns, NX_NULL, (UCHAR *)"_http._tcp", NX_NULL,
                                             index, &g_query_service);
        if (status == NX_MDNS_NO_MORE_ENTRIES)
        {
            break;
        }
        if (status != NX_MDNS_SUCCESS)
        {
            EXAMPLE_LOG_WARN(TAG, "round=%lu cache lookup failed=0x%x", round, status);
            return;
        }
        ULONG address = g_query_service.service_ipv4;
        if (address == NX_EX_LOCAL_IP || address == 0u || g_query_service.service_port == 0u ||
            g_query_service.service_name == NX_NULL)
        {
            continue;
        }
        nx_example_format_ipv4(address, ip_str, sizeof(ip_str));
        if (address == NX_EX_PEER_IP)
        {
            matched = NX_TRUE;
        }
        EXAMPLE_LOG_INFO(TAG, "round=%lu discovered %s (%s:%u) target=%u", round,
                         (const char *)g_query_service.service_name, ip_str,
                         (unsigned)g_query_service.service_port,
                         (unsigned)(address == NX_EX_PEER_IP));
    }
    if (matched == NX_FALSE)
    {
        nx_example_format_ipv4(NX_EX_PEER_IP, ip_str, sizeof(ip_str));
        EXAMPLE_LOG_INFO(TAG, "round=%lu waiting for _http._tcp peer=%s", round, ip_str);
    }
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "mdns_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "mdns_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_udp_enable(&g_ip));
    /* mDNS 依赖 224.0.0.251:5353 组播，必须先启用 IGMP。 */
    EXAMPLE_CHECK(nx_igmp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    /* 1. 创建 mDNS 实例并声明本地主机名 wch-node.local。 */
    EXAMPLE_CHECK(nx_mdns_create(&g_mdns, &g_ip, &g_pool, NX_EX_WORKER_PRIO, g_mdns_stack,
                                 sizeof(g_mdns_stack), (UCHAR *)"wch-node", g_mdns_local_cache,
                                 sizeof(g_mdns_local_cache), g_mdns_peer_cache,
                                 sizeof(g_mdns_peer_cache), mdns_probing_notify));
    EXAMPLE_CHECK(nx_mdns_service_notify_set(&g_mdns, 0xFFFFFFFFUL, mdns_service_change_notify));
    EXAMPLE_CHECK(nx_mdns_enable(&g_mdns, 0u));

    /* 2. 向局域网注册本机 HTTP 服务：wch-device._http._tcp.local (端口 80)。 */
    EXAMPLE_CHECK(nx_mdns_service_add(&g_mdns, (UCHAR *)"wch-device", (UCHAR *)"_http._tcp",
                                      NX_NULL, (UCHAR *)"board=wch;path=/", 120u, 0u, 0u, 80u,
                                      NX_TRUE, 0u));
    EXAMPLE_LOG_INFO(TAG, "mDNS enabled: host=wch-node.local service=wch-device._http._tcp:80");

    /* 3. 启动持续服务监听查询，同时周期性演示一次性查询与缓存查找。 */
    EXAMPLE_CHECK(
        nx_mdns_service_continuous_query(&g_mdns, NX_NULL, (UCHAR *)"_http._tcp", NX_NULL));

    ULONG round = 0u;
    for (;;)
    {
        ULONG link_up = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &link_up);

        if (link_up != NX_FALSE)
        {
            ++round;
            UINT q_rc =
                nx_mdns_service_one_shot_query(&g_mdns, NX_NULL, (UCHAR *)"_http._tcp", NX_NULL,
                                               &g_query_service, example_ms_to_ticks(1000u));
            if (q_rc == NX_MDNS_SUCCESS)
            {
                char ip_str[20];
                nx_example_format_ipv4(g_query_service.service_ipv4, ip_str, sizeof(ip_str));
                EXAMPLE_LOG_INFO(TAG, "round=%lu one-shot %s (%s:%u)", round,
                                 g_query_service.service_name
                                     ? (const char *)g_query_service.service_name
                                     : "(unknown)",
                                 ip_str, (unsigned)g_query_service.service_port);
            }
            else
            {
                EXAMPLE_LOG_INFO(TAG, "round=%lu one-shot query status=0x%x probes=%lu peers=%lu",
                                 round, q_rc, g_probe_events, g_peer_events);
            }
            report_http_peers(round);
            example_platform_heartbeat(round);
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

    return tx_thread_create(&g_app_thread, "nx_mdns", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
