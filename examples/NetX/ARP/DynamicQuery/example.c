/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo ARP 表管理示例：静态表项、动态表项设置、IP/MAC 双向查找与免费 ARP 发送。
 */
#include "nx_example_common.h"

#define TAG "NX_ARP"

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

/** @brief 打印当前 ARP 统计信息。 */
static void log_arp_stats(const char *stage)
{
    ULONG req_tx = 0u;
    ULONG req_rx = 0u;
    ULONG rsp_tx = 0u;
    ULONG rsp_rx = 0u;
    ULONG dyn_cnt = 0u;
    ULONG stat_cnt = 0u;
    ULONG aged_cnt = 0u;
    ULONG inv_cnt = 0u;

    EXAMPLE_CHECK(nx_arp_info_get(&g_ip, &req_tx, &req_rx, &rsp_tx, &rsp_rx, &dyn_cnt, &stat_cnt,
                                  &aged_cnt, &inv_cnt));
    EXAMPLE_LOG_INFO(TAG, "[%s] static=%lu dynamic=%lu req_tx=%lu rsp_rx=%lu", stage, stat_cnt,
                     dyn_cnt, req_tx, rsp_rx);
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char ip_str[20];
    char mac_str[20];

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "arp_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "arp_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    /* 1. 创建一条静态 ARP 映射（永久有效，不参与老化）。 */
    const ULONG static_ip = IP_ADDRESS(192u, 168u, 41u, 100u);
    const ULONG static_msw = 0x00000211UL;
    const ULONG static_lsw = 0x22334455UL;
    EXAMPLE_CHECK(nx_arp_static_entry_create(&g_ip, static_ip, static_msw, static_lsw));

    /* 2. 注入一条动态 ARP 表项，用于演示动态表项查找与批量失效。 */
    const ULONG dyn_ip = IP_ADDRESS(192u, 168u, 41u, 101u);
    const ULONG dyn_msw = 0x000002AAUL;
    const ULONG dyn_lsw = 0xBBCCDDEEUL;
    EXAMPLE_CHECK(nx_arp_dynamic_entry_set(&g_ip, dyn_ip, dyn_msw, dyn_lsw));
    log_arp_stats("after_insert");

    /* 3. 核对静态 MAC，并双向查找动态映射。 */
    ULONG found_msw = 0u;
    ULONG found_lsw = 0u;
    ULONG found_ip = 0u;
    EXAMPLE_CHECK(nx_arp_hardware_address_find(&g_ip, static_ip, &found_msw, &found_lsw));
    EXAMPLE_ASSERT(found_msw == static_msw && found_lsw == static_lsw);

    nx_example_format_mac(found_msw, found_lsw, mac_str, sizeof(mac_str));
    EXAMPLE_CHECK(nx_arp_hardware_address_find(&g_ip, dyn_ip, &found_msw, &found_lsw));
    EXAMPLE_ASSERT(found_msw == dyn_msw && found_lsw == dyn_lsw);
    EXAMPLE_CHECK(nx_arp_ip_address_find(&g_ip, &found_ip, found_msw, found_lsw));
    EXAMPLE_ASSERT(found_ip == dyn_ip);

    nx_example_format_ipv4(found_ip, ip_str, sizeof(ip_str));
    EXAMPLE_LOG_INFO(TAG, "static MAC=%s, reverse dynamic IP=%s", mac_str, ip_str);

    /* 4. 失效后，地址查询仍可能命中动态池首槽的旧值。按 IP 删除只搜索活跃表，
     * 因此必须返回 NX_ENTRY_NOT_FOUND，且静态映射的 MAC 必须保持不变。 */
    EXAMPLE_CHECK(nx_arp_dynamic_entries_invalidate(&g_ip));
    EXAMPLE_CHECK_STATUS(nx_arp_entry_delete(&g_ip, dyn_ip), NX_ENTRY_NOT_FOUND);
    EXAMPLE_CHECK(nx_arp_hardware_address_find(&g_ip, static_ip, &found_msw, &found_lsw));
    EXAMPLE_ASSERT(found_msw == static_msw && found_lsw == static_lsw);
    log_arp_stats("after_invalidate_dyn");

    /* 5. 删除静态表项并广播免费 ARP 宣告本机地址。 */
    EXAMPLE_CHECK(nx_arp_static_entry_delete(&g_ip, static_ip, static_msw, static_lsw));
    EXAMPLE_CHECK_STATUS(nx_arp_entry_delete(&g_ip, static_ip), NX_ENTRY_NOT_FOUND);
    UINT garp_rc = nx_arp_gratuitous_send(&g_ip, NX_NULL);
    EXAMPLE_LOG_INFO(TAG, "gratuitous ARP send=%s", nx_example_status_str(garp_rc));
    log_arp_stats("after_cleanup");

    /* 6. 持续轮询链路并观察局域网对端（NX_EX_PEER_IP）的动态 ARP 解析结果。 */
    ULONG cycle = 0u;
    for (;;)
    {
        ULONG link_up = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &link_up);

        ++cycle;
        example_platform_heartbeat(cycle);
        if ((cycle % 200u) == 0u)
        {
            ULONG p_msw = 0u;
            ULONG p_lsw = 0u;
            UINT find_rc = nx_arp_hardware_address_find(&g_ip, NX_EX_PEER_IP, &p_msw, &p_lsw);
            if (find_rc == NX_SUCCESS)
            {
                nx_example_format_mac(p_msw, p_lsw, mac_str, sizeof(mac_str));
                EXAMPLE_LOG_INFO(TAG, "peer ARP resolved: %s", mac_str);
            }
            else
            {
                EXAMPLE_LOG_INFO(TAG, "link=%lu peer ARP pending (%s)", link_up,
                                 nx_example_status_str(find_rc));
            }
        }
        (void)tx_thread_sleep(example_ms_to_ticks(10u));
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_arp", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
