/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo 网络吞吐性能测试与直连回显服务（兼容 V307/V317/H417 高速实测与 RAM
 * 驱动环回基准）。
 */
#include "nx_example_common.h"

#define TAG "NX_BENCH"

#ifndef BENCH_PORT
#define BENCH_PORT 5007u
#endif

/* 按目标芯片内存与网口速率分层配置收发窗口、包池和线程栈：
 * - CH32H417（256+ KiB SRAM，100M PHY）：大包池与大 TCP 滑动窗口，追求全双工高速吞吐；
 * - CH32V317（32 KiB SRAM，100M RMII）：11 包主池 + 4 段 TCP 窗口，平衡吞吐与内存上限；
 * - CH32V307（32 KiB SRAM，10M 内置 PHY）：9 包主池 + 2 段 TCP 窗口；
 * - RAM 虚拟驱动：紧凑配置，并内置本地环回客户端自动跑出基准吞吐。 */
#if defined(Core_V3F) || defined(Core_V5F)
#ifdef WCH_NETX
#define BENCH_PACKET_COUNT 32u
#define BENCH_TCP_WINDOW (24u * 1460u)
#define BENCH_UDP_DEPTH 24u
#else
#define BENCH_PACKET_COUNT 16u
#define BENCH_TCP_WINDOW (8u * 1460u)
#define BENCH_UDP_DEPTH 8u
#endif
#define BENCH_ARP_COUNT 8u
#define BENCH_APP_STACK 2048u
#define BENCH_IP_STACK 3072u
#define BENCH_TCP_STACK 2048u
#elif defined(WCH_NETX_V317)
#define BENCH_PACKET_COUNT 11u
#define BENCH_TCP_WINDOW (4u * 1460u)
#define BENCH_UDP_DEPTH 5u
#define BENCH_ARP_COUNT 3u
#define BENCH_APP_STACK 1152u
#define BENCH_IP_STACK 1920u
#define BENCH_TCP_STACK 1280u
#elif defined(WCH_NETX)
#define BENCH_PACKET_COUNT 9u
#define BENCH_TCP_WINDOW (2u * 1460u)
#define BENCH_UDP_DEPTH 3u
#define BENCH_ARP_COUNT 3u
#define BENCH_APP_STACK 1536u
#define BENCH_IP_STACK 2048u
#define BENCH_TCP_STACK 1536u
#else
#define BENCH_PACKET_COUNT NX_EX_PACKET_COUNT
#define BENCH_TCP_WINDOW 2048u
#define BENCH_UDP_DEPTH 4u
#define BENCH_ARP_COUNT NX_EX_ARP_ENTRIES
#define BENCH_APP_STACK NX_EX_APP_STACK_SIZE
#define BENCH_IP_STACK NX_EX_IP_STACK_SIZE
#define BENCH_TCP_STACK NX_EX_APP_STACK_SIZE
#endif

#define BENCH_POOL_BYTES (BENCH_PACKET_COUNT * (sizeof(NX_PACKET) + NX_EX_PAYLOAD_SIZE))

static TX_THREAD g_app_thread;
static TX_THREAD g_tcp_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_app_stack[BENCH_APP_STACK];
static EXAMPLE_STACK_ALIGN UCHAR g_tcp_stack[BENCH_TCP_STACK];

static NX_PACKET_POOL g_pool;
static EXAMPLE_STACK_ALIGN NX_EXAMPLE_DMA UCHAR g_pool_area[BENCH_POOL_BYTES];

#ifdef NX_ENABLE_DUAL_PACKET_POOL
static NX_PACKET_POOL g_ctrl_pool;
static EXAMPLE_STACK_ALIGN UCHAR g_ctrl_pool_area[NX_EX_CTRL_POOL_BYTES];
#else
static NX_PACKET_POOL g_ctrl_pool;
static UCHAR g_ctrl_pool_area[1];
#endif

static NX_IP g_ip;
static EXAMPLE_STACK_ALIGN UCHAR g_ip_stack[BENCH_IP_STACK];
static NX_ARP g_arp_cache[BENCH_ARP_COUNT];

static NX_UDP_SOCKET g_udp_socket;
static NX_TCP_SOCKET g_tcp_socket;

/** @brief 供调试器或吞吐统计观测的 TCP/UDP 累计回显字节数与包数。 */
volatile ULONG tcp_echo_bytes = 0u;
volatile ULONG udp_echo_bytes = 0u;
volatile ULONG udp_echo_packets = 0u;

/** @brief 将采样间隔内的字节数换算为 KiB/s。先按无符号数求差，再扩宽乘除。 */
static ULONG rate_kib_per_second(ULONG bytes, ULONG elapsed, ULONG units_per_second)
{
    if (elapsed == 0u)
    {
        return 0u;
    }
    return (ULONG)(((uint64_t)bytes * units_per_second) / ((uint64_t)elapsed * 1024u));
}

/** @brief 零拷贝回显单个 UDP 数据报；仅在提取或发送失败时释放数据包。 */
static void echo_udp_packet(NX_PACKET *packet)
{
    ULONG peer_ip = 0u;
    UINT peer_port = 0u;
    ULONG len = packet->nx_packet_length;

    if (nx_udp_source_extract(packet, &peer_ip, &peer_port) == NX_SUCCESS &&
        nx_udp_socket_send(&g_udp_socket, packet, peer_ip, peer_port) == NX_SUCCESS)
    {
        udp_echo_bytes += len;
        ++udp_echo_packets;
    }
    else
    {
        EXAMPLE_CHECK(nx_packet_release(packet));
    }
}

/** @brief 独立 TCP 吞吐回显线程：单连接全速转发，阻塞不拖累主线程 10 ms 链路维护。 */
static void tcp_echo_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    EXAMPLE_CHECK(nx_tcp_socket_create(&g_ip, &g_tcp_socket, "bench_tcp", NX_IP_NORMAL,
                                       NX_DONT_FRAGMENT, NX_IP_TIME_TO_LIVE, BENCH_TCP_WINDOW,
                                       NX_NULL, NX_NULL));
    EXAMPLE_CHECK(nx_tcp_server_socket_listen(&g_ip, BENCH_PORT, &g_tcp_socket, 2u, NX_NULL));

    for (;;)
    {
        if (nx_tcp_server_socket_accept(&g_tcp_socket, NX_WAIT_FOREVER) == NX_SUCCESS)
        {
            NX_PACKET *pkt = NX_NULL;
            while (nx_tcp_socket_receive(&g_tcp_socket, &pkt, 30u * NX_IP_PERIODIC_RATE) ==
                   NX_SUCCESS)
            {
                ULONG len = pkt->nx_packet_length;
                if (nx_tcp_socket_send(&g_tcp_socket, pkt, NX_IP_PERIODIC_RATE) != NX_SUCCESS)
                {
                    EXAMPLE_CHECK(nx_packet_release(pkt));
                    break;
                }
                tcp_echo_bytes += len;
            }
        }

        (void)nx_tcp_socket_disconnect(&g_tcp_socket, NX_IP_PERIODIC_RATE);
        EXAMPLE_CHECK(nx_tcp_server_socket_unaccept(&g_tcp_socket));
        UINT relisten_rc = nx_tcp_server_socket_relisten(&g_ip, BENCH_PORT, &g_tcp_socket);
        if (relisten_rc != NX_SUCCESS && relisten_rc != NX_CONNECTION_PENDING)
        {
            EXAMPLE_CHECK(relisten_rc);
        }
    }
}

#ifdef WCH_NETX_USE_RAM_DRIVER
/** @brief RAM 虚拟驱动模式下执行一轮 UDP 本地环回基准，测量软件协议栈吞吐能力。 */
static void run_ram_loopback_bench(void)
{
    static NX_UDP_SOCKET client_sock;
    static UCHAR payload[512];
    memset(payload, 0x5Au, sizeof(payload));

    EXAMPLE_CHECK(nx_udp_socket_create(&g_ip, &client_sock, "bench_cli", NX_IP_NORMAL,
                                       NX_DONT_FRAGMENT, NX_IP_TIME_TO_LIVE, 4u));
    EXAMPLE_CHECK(nx_udp_socket_bind(&client_sock, NX_ANY_PORT, example_ms_to_ticks(500u)));

    const UINT rounds = 64u;
    ULONG start_cycle = example_platform_cycle_get();
    ULONG ok_bytes = 0u;

    for (UINT i = 0u; i < rounds; ++i)
    {
        NX_PACKET *tx = NX_NULL;
        if (nx_packet_allocate(&g_pool, &tx, NX_UDP_PACKET, example_ms_to_ticks(200u)) !=
            NX_SUCCESS)
        {
            break;
        }
        if (nx_packet_data_append(tx, payload, sizeof(payload), &g_pool,
                                  example_ms_to_ticks(200u)) != NX_SUCCESS ||
            nx_udp_socket_send(&client_sock, tx, NX_EX_LOCAL_IP, BENCH_PORT) != NX_SUCCESS)
        {
            EXAMPLE_CHECK(nx_packet_release(tx));
            break;
        }

        NX_PACKET *srv_pkt = NX_NULL;
        if (nx_udp_socket_receive(&g_udp_socket, &srv_pkt, example_ms_to_ticks(200u)) ==
                NX_SUCCESS &&
            srv_pkt != NX_NULL)
        {
            echo_udp_packet(srv_pkt);
        }

        NX_PACKET *rx = NX_NULL;
        if (nx_udp_socket_receive(&client_sock, &rx, example_ms_to_ticks(200u)) == NX_SUCCESS &&
            rx != NX_NULL)
        {
            ok_bytes += rx->nx_packet_length;
            EXAMPLE_CHECK(nx_packet_release(rx));
        }
    }

    ULONG elapsed_us = example_cycles_to_us(start_cycle, example_platform_cycle_get());
    ULONG kib_per_s = rate_kib_per_second(ok_bytes, elapsed_us, 1000000u);
    EXAMPLE_LOG_INFO(TAG, "RAM loopback bench: %lu B in %lu us (~%lu KiB/s)", ok_bytes, elapsed_us,
                     kib_per_s);

    EXAMPLE_CHECK(nx_udp_socket_unbind(&client_sock));
    EXAMPLE_CHECK(nx_udp_socket_delete(&client_sock));
}
#endif

/** @brief 主应用线程：装配协议栈、启动 TCP 回显线程，并以 10 ms 周期并行服务 UDP 回显与 PHY 轮询。
 */
static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char ip_str[20];

    (void)tx_thread_sleep(example_ms_to_ticks(100u));

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "bench_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "wch_bench", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_udp_enable(&g_ip));
    EXAMPLE_CHECK(nx_tcp_enable(&g_ip));

    EXAMPLE_CHECK(nx_udp_socket_create(&g_ip, &g_udp_socket, "bench_udp", NX_IP_NORMAL,
                                       NX_DONT_FRAGMENT, NX_IP_TIME_TO_LIVE, BENCH_UDP_DEPTH));
    EXAMPLE_CHECK(nx_udp_socket_bind(&g_udp_socket, BENCH_PORT, NX_NO_WAIT));

    /* 两个回显线程同优先级轮转，持续积压的 UDP 数据报不会饿死 TCP 线程。 */
    EXAMPLE_CHECK(tx_thread_create(&g_tcp_thread, "bench_tcp", tcp_echo_thread_entry, 0u,
                                   g_tcp_stack, sizeof(g_tcp_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO,
                                   1u, TX_AUTO_START));

    nx_example_format_ipv4(NX_EX_LOCAL_IP, ip_str, sizeof(ip_str));
    EXAMPLE_LOG_INFO(TAG, "driver=%s echo bench ready on %s:%u (pkts=%u win=%u)",
                     NX_EXAMPLE_DRIVER_NAME, ip_str, BENCH_PORT, (unsigned)BENCH_PACKET_COUNT,
                     (unsigned)BENCH_TCP_WINDOW);

#ifdef WCH_NETX_USE_RAM_DRIVER
    run_ram_loopback_bench();
#endif

    ULONG poll_interval = example_ms_to_ticks(10u);
    ULONG next_poll = tx_time_get();
    ULONG last_report = tx_time_get();
    ULONG prev_tcp_bytes = 0u;
    ULONG prev_udp_bytes = 0u;
    ULONG prev_link = NX_FALSE;

    for (;;)
    {
        ULONG now = tx_time_get();
        LONG delta = (LONG)(next_poll - now);
        ULONG wait_ticks = (delta > 0) ? (ULONG)delta : NX_NO_WAIT;

        NX_PACKET *pkt = NX_NULL;
        if (nx_udp_socket_receive(&g_udp_socket, &pkt, wait_ticks) == NX_SUCCESS && pkt != NX_NULL)
        {
            echo_udp_packet(pkt);
            example_platform_heartbeat(udp_echo_packets);
        }

        now = tx_time_get();
        if ((LONG)(now - next_poll) >= 0)
        {
            ULONG link_up = NX_FALSE;
            (void)nx_example_link_poll(&g_ip, &link_up);
            if (link_up != prev_link)
            {
                prev_link = link_up;
                EXAMPLE_LOG_INFO(TAG, "eth link=%lu", link_up);
            }
            example_platform_heartbeat(udp_echo_packets + (tcp_echo_bytes >> 10));
            next_poll = now + poll_interval;
        }

        if (example_timeout_expired(last_report, now, example_ms_to_ticks(2000u)))
        {
            ULONG dt_ms = example_ticks_to_ms(example_ticks_elapsed(last_report, now));
            ULONG cur_tcp = tcp_echo_bytes;
            ULONG cur_udp = udp_echo_bytes;
            ULONG tcp_rate = rate_kib_per_second(cur_tcp - prev_tcp_bytes, dt_ms, 1000u);
            ULONG udp_rate = rate_kib_per_second(cur_udp - prev_udp_bytes, dt_ms, 1000u);
            if (cur_tcp != prev_tcp_bytes || cur_udp != prev_udp_bytes)
            {
                EXAMPLE_LOG_INFO(TAG,
                                 "throughput: TCP=%lu KiB/s (tot=%lu B) UDP=%lu KiB/s (pkts=%lu)",
                                 tcp_rate, cur_tcp, udp_rate, udp_echo_packets);
            }
            prev_tcp_bytes = cur_tcp;
            prev_udp_bytes = cur_udp;
            last_report = now;
        }
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_bench", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, 1u, TX_AUTO_START);
}
