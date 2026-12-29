/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo ICMP Ping 发送与应答解析示例（含自环验证与对端 RTT 测量）。
 */
#include "nx_example_common.h"

#define TAG "NX_PING"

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

/** @brief 执行一次 ICMP Ping 请求，校验应答载荷并严格释放响应数据包。 */
static UINT do_ping_once(ULONG target_ip, ULONG seq)
{
    static CHAR payload[] = "WCH-NetX-ICMP-Ping-Payload";
    char ip_str[20];
    nx_example_format_ipv4(target_ip, ip_str, sizeof(ip_str));

    NX_PACKET *response = NX_NULL;
    ULONG start_tick = tx_time_get();
    UINT status = nx_icmp_ping(&g_ip, target_ip, payload, (ULONG)(sizeof(payload) - 1u), &response,
                               example_ms_to_ticks(1000u));
    ULONG rtt_ms = example_ticks_to_ms(example_ticks_elapsed(start_tick, tx_time_get()));

    if (status == NX_SUCCESS && response != NX_NULL)
    {
        CHAR reply_buf[48];
        ULONG reply_len = 0u;
        UINT ret = nx_packet_data_retrieve(response, reply_buf, &reply_len);
        /* 无论提取结果如何，收到应答包后都必须释放。 */
        EXAMPLE_CHECK(nx_packet_release(response));

        UINT match = (ret == NX_SUCCESS && reply_len == (ULONG)(sizeof(payload) - 1u) &&
                      memcmp(reply_buf, payload, reply_len) == 0);
        EXAMPLE_LOG_INFO(TAG, "seq=%lu reply from %s len=%lu rtt=%lums match=%u", seq, ip_str,
                         reply_len, rtt_ms, match);
    }
    else
    {
        EXAMPLE_LOG_WARN(TAG, "seq=%lu ping %s failed: %s (0x%x)", seq, ip_str,
                         nx_example_status_str(status), status);
    }
    return status;
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "ping_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "ping_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    /* RAM 虚拟驱动默认无外部对端，向本机地址发送自环 Ping；真实 ETH 下 Ping 局域网对端。 */
#ifdef WCH_NETX_USE_RAM_DRIVER
    const ULONG target_ip = NX_EX_LOCAL_IP;
#else
    const ULONG target_ip = NX_EX_PEER_IP;
#endif

    ULONG seq = 0u;
    for (;;)
    {
        ULONG link_up = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &link_up);

        if (link_up != NX_FALSE)
        {
            ++seq;
            (void)do_ping_once(target_ip, seq);

            ULONG sent = 0u;
            ULONG timeouts = 0u;
            ULONG susp = 0u;
            ULONG recv = 0u;
            ULONG csum_err = 0u;
            ULONG unhandled = 0u;
            EXAMPLE_CHECK(
                nx_icmp_info_get(&g_ip, &sent, &timeouts, &susp, &recv, &csum_err, &unhandled));
            EXAMPLE_LOG_INFO(TAG, "icmp stats: sent=%lu recv=%lu timeouts=%lu", sent, recv,
                             timeouts);
            example_platform_heartbeat(seq);
        }

        /* 每次间隔约 1 秒期间保持每 20 ms 轮询一次链路。 */
        for (UINT i = 0u; i < 50u; ++i)
        {
            (void)nx_example_link_poll(&g_ip, NULL);
            (void)tx_thread_sleep(example_ms_to_ticks(20u));
        }
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_ping", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
