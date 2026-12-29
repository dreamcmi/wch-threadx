/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo IPv6 双栈地址配置（链路本地 + 静态全局地址）、邻居缓存查询与 ICMPv6 Ping 示例。
 */
#include "nx_example_common.h"

#ifndef FEATURE_NX_IPV6
#error "NetX/IPv6/AddressPing requires IPv6 enabled (do not define NX_DISABLE_IPV6)"
#endif

#define TAG "NX_IPV6"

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

/** @brief 将 128 位 IPv6 地址（4 个主机字节序 ULONG）格式化为标准 8 组十六进制字符串。 */
static void format_ipv6(const ULONG addr[4], char *buf, size_t size)
{
    static const char hex[] = "0123456789abcdef";
    size_t pos = 0u;
    for (UINT w = 0u; w < 4u; ++w)
    {
        USHORT hi = (USHORT)((addr[w] >> 16) & 0xFFFFu);
        USHORT lo = (USHORT)(addr[w] & 0xFFFFu);
        USHORT parts[2] = {hi, lo};
        for (UINT p = 0u; p < 2u; ++p)
        {
            if ((w > 0u || p > 0u) && pos + 1u < size)
            {
                buf[pos++] = ':';
            }
            for (int shift = 12; shift >= 0; shift -= 4)
            {
                if (pos + 1u < size)
                {
                    buf[pos++] = hex[(parts[p] >> shift) & 0x0Fu];
                }
            }
        }
    }
    if (size > 0u)
    {
        buf[pos] = '\0';
    }
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char v6_str[44];
    char mac_str[20];

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "v6_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "v6_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));

    /* 1. 启用 IPv6 协议栈与双栈 ICMP（同时支持 ICMPv4 和 ICMPv6）。 */
    EXAMPLE_CHECK(nxd_ipv6_enable(&g_ip));
    EXAMPLE_CHECK(nxd_icmp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    /* 2. 配置基于接口 MAC 自动生成的链路本地地址（fe80::/10）。 */
    UINT ll_index = 0u;
    EXAMPLE_CHECK(nxd_ipv6_address_set(&g_ip, 0u, NX_NULL, 10u, &ll_index));

    /* 3. 配置静态全局唯一本地地址（ULA）fd00:0041::7/64。 */
    NXD_ADDRESS local_v6;
    local_v6.nxd_ip_version = NX_IP_VERSION_V6;
    local_v6.nxd_ip_address.v6[0] = 0xFD000041UL;
    local_v6.nxd_ip_address.v6[1] = 0x00000000UL;
    local_v6.nxd_ip_address.v6[2] = 0x00000000UL;
    local_v6.nxd_ip_address.v6[3] = 0x00000007UL;

    UINT glb_index = 0u;
    EXAMPLE_CHECK(nxd_ipv6_address_set(&g_ip, 0u, &local_v6, 64u, &glb_index));

    /* 4. DAD 完成前地址尚不可用，持续维护 PHY，等两个地址均可回读才启动 Ping。 */
    NXD_ADDRESS link_local = {.nxd_ip_version = NX_IP_VERSION_V6};
    NXD_ADDRESS global = {.nxd_ip_version = NX_IP_VERSION_V6};
    ULONG ll_prefix = 0u;
    ULONG glb_prefix = 0u;
    UINT if_idx = 0u;
    ULONG start = tx_time_get();
    for (;;)
    {
        (void)nx_example_link_poll(&g_ip, NULL);
        UINT ll_rc = nxd_ipv6_address_get(&g_ip, ll_index, &link_local, &ll_prefix, &if_idx);
        UINT glb_rc = nxd_ipv6_address_get(&g_ip, glb_index, &global, &glb_prefix, &if_idx);
        if (ll_rc == NX_SUCCESS && glb_rc == NX_SUCCESS)
        {
            break;
        }
        if (example_timeout_expired(start, tx_time_get(), example_ms_to_ticks(10000u)))
        {
            EXAMPLE_LOG_WARN(TAG, "IPv6 address wait timeout ll=0x%x global=0x%x, retry", ll_rc,
                             glb_rc);
            start = tx_time_get();
        }
        (void)tx_thread_sleep(example_ms_to_ticks(20u));
    }
    format_ipv6(link_local.nxd_ip_address.v6, v6_str, sizeof(v6_str));
    EXAMPLE_LOG_INFO(TAG, "IPv6 link-local [%u]: %s/%lu", ll_index, v6_str, ll_prefix);
    format_ipv6(global.nxd_ip_address.v6, v6_str, sizeof(v6_str));
    EXAMPLE_LOG_INFO(TAG, "IPv6 global     [%u]: %s/%lu", glb_index, v6_str, glb_prefix);

    /* RAM 驱动模式下 Ping 本机 ULA 自环验证；真实 ETH 下 Ping 对端 fd00:0041::8。 */
    NXD_ADDRESS target_v6 = local_v6;
#ifndef WCH_NETX_USE_RAM_DRIVER
    target_v6.nxd_ip_address.v6[3] = 0x00000008UL;
#endif
    format_ipv6(target_v6.nxd_ip_address.v6, v6_str, sizeof(v6_str));

    ULONG seq = 0u;
    for (;;)
    {
        ULONG link_up = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &link_up);

        if (link_up != NX_FALSE)
        {
            ++seq;
            static CHAR payload[] = "WCH-NetX-ICMPv6-Ping";
            NX_PACKET *rsp_pkt = NX_NULL;
            ULONG start_tick = tx_time_get();
            UINT rc = nxd_icmp_ping(&g_ip, &target_v6, payload, (ULONG)(sizeof(payload) - 1u),
                                    &rsp_pkt, example_ms_to_ticks(1500u));
            ULONG rtt_ms = example_ticks_to_ms(example_ticks_elapsed(start_tick, tx_time_get()));

            if (rc == NX_SUCCESS && rsp_pkt != NX_NULL)
            {
                ULONG rsp_len = rsp_pkt->nx_packet_length;
                EXAMPLE_CHECK(nx_packet_release(rsp_pkt));
                EXAMPLE_LOG_INFO(TAG, "seq=%lu ICMPv6 reply from %s (%lu B, %lums)", seq, v6_str,
                                 rsp_len, rtt_ms);

                /* 顺带查询 ICMPv6 邻居发现（NDP）缓存表中对应的硬件 MAC 地址。 */
                ULONG mac_msw = 0u;
                ULONG mac_lsw = 0u;
                UINT nd_if = 0u;
                if (nxd_nd_cache_hardware_address_find(&g_ip, &target_v6, &mac_msw, &mac_lsw,
                                                       &nd_if) == NX_SUCCESS)
                {
                    nx_example_format_mac(mac_msw, mac_lsw, mac_str, sizeof(mac_str));
                    EXAMPLE_LOG_INFO(TAG, "NDP cache resolved MAC=%s (if=%u)", mac_str, nd_if);
                }
            }
            else
            {
                EXAMPLE_LOG_WARN(TAG, "seq=%lu ICMPv6 ping %s failed (0x%x)", seq, v6_str, rc);
            }
            example_platform_heartbeat(seq);
        }

        for (UINT i = 0u; i < 100u; ++i)
        {
            (void)nx_example_link_poll(&g_ip, NULL);
            (void)tx_thread_sleep(example_ms_to_ticks(20u));
        }
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_ipv6", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
