/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx.c
 * @brief CH32V307 和 CH32V317 直连示例，使用内置 PHY 应答 ICMP、UDP 和 TCP。
 */
#include "../example.h"
#include "netx_driver.h"

#ifdef WCH_NETX_V317
#define WCH_NETX_NAME "V317"
#define WCH_NETX_DEFAULT_IP IP_ADDRESS(169, 254, 31, 7)
#define PACKET_COUNT 11
/* 避免第五个满长段挤占 RX 换包和处理对端 ACK 所需的包。 */
#define TCP_WINDOW (4u * 1460u)
#define UDP_DEPTH 5u
#else
#define WCH_NETX_NAME "V307"
#define WCH_NETX_DEFAULT_IP IP_ADDRESS(169, 254, 30, 7)
#define PACKET_COUNT 9
#define TCP_WINDOW (2u * 1460u)
#define UDP_DEPTH 3u
#endif
#ifndef WCH_NETX_ADDRESS
#define WCH_NETX_ADDRESS WCH_NETX_DEFAULT_IP
#endif
#ifndef WCH_NETX_MASK
#define WCH_NETX_MASK IP_ADDRESS(255, 255, 0, 0)
#endif

#define ECHO_PORT 5007u
/* TCP 窗口按字节计量，连续短段可能先占满包池。给 RX 换包和窗口更新 ACK 留出余量。 */
#define PACKET_LOW_WATERMARK 2u
/* NetX 优先从辅助池分配 TCP 控制包。计入以太头、IPv4、TCP 选项及探测字节。 */
#define CONTROL_PAYLOAD 80u

static TX_THREAD application, server;
static NX_PACKET_POOL pool, control_pool;
static NX_IP ip;
static NX_UDP_SOCKET echo_socket;
static NX_TCP_SOCKET stream;
#ifdef WCH_NETX_V317
/* 百兆连续收发时要同时容纳 4 个 RX 槽、4 个未确认的 TCP 段和换包、应答所需的包。 */
static _Alignas(16) UCHAR app_stack[1152], ip_stack[1920], tcp_stack[1280];
#else
static _Alignas(16) UCHAR app_stack[2048], ip_stack[3072], tcp_stack[2048];
#endif
static _Alignas(16) UCHAR packets[PACKET_COUNT * (sizeof(NX_PACKET) + WCH_NETX_PAYLOAD)];
static _Alignas(16) UCHAR controls[4 * (sizeof(NX_PACKET) + CONTROL_PAYLOAD)];
/* 直连示例只需缓存少量对端，在 32 KiB SRAM 内给控制包留出空间。 */
static NX_ARP arp_cache[3];
volatile ULONG example_count;
volatile ULONG tcp_echo_bytes;

/** @brief 复用接收包应答。发送成功即转移所有权，只有失败时由调用者释放。 */
static void echo_datagram(NX_PACKET *packet)
{
    ULONG peer;
    UINT port;
    if (nx_udp_source_extract(packet, &peer, &port) == NX_SUCCESS &&
        nx_udp_socket_send(&echo_socket, packet, peer, port) == NX_SUCCESS)
        ++example_count;
    else
        example_check(nx_packet_release(packet));
}

/** @brief 一次服务一条 TCP 连接。等待和超时只影响此线程，不拖延链路维护。
 *  @param input 未使用。
 */
static void tcp_entry(ULONG input)
{
    (void)input;
    example_check(nx_tcp_socket_create(&ip, &stream, "TCP echo", NX_IP_NORMAL, NX_DONT_FRAGMENT,
                                       NX_IP_TIME_TO_LIVE, TCP_WINDOW, NX_NULL, NX_NULL));
    example_check(nx_tcp_server_socket_listen(&ip, ECHO_PORT, &stream, 1, NX_NULL));
    for (;;)
    {
        if (nx_tcp_server_socket_accept(&stream, NX_WAIT_FOREVER) == NX_SUCCESS)
        {
            NX_PACKET *packet;
            while (nx_tcp_socket_receive(&stream, &packet, 30 * NX_IP_PERIODIC_RATE) == NX_SUCCESS)
            {
                ULONG length = packet->nx_packet_length;
                if (nx_tcp_socket_send(&stream, packet, NX_IP_PERIODIC_RATE) != NX_SUCCESS)
                {
                    example_check(nx_packet_release(packet));
                    break;
                }
                tcp_echo_bytes += length;
            }
        }
        /* 对端也可能已断开。归还本次连接后重新监听，排队的 SYN 可能立即被接受。 */
        (void)nx_tcp_socket_disconnect(&stream, NX_IP_PERIODIC_RATE);
        example_check(nx_tcp_server_socket_unaccept(&stream));
        UINT status = nx_tcp_server_socket_relisten(&ip, ECHO_PORT, &stream);
        if (status != NX_CONNECTION_PENDING)
            example_check(status);
    }
}

/** @brief 在应用线程启动协议栈。接收等待到下一个 PHY 轮询点，持续收包时也按时维护链路。 */
static void netx_entry(ULONG input)
{
    (void)input;
    example_check(tx_thread_sleep(TX_TIMER_TICKS_PER_SECOND / 10));
    example_check(
        nx_packet_pool_create(&pool, "packets", WCH_NETX_PAYLOAD, packets, sizeof(packets)));
    example_check(nx_packet_pool_low_watermark_set(&pool, PACKET_LOW_WATERMARK));
    example_check(nx_packet_pool_create(&control_pool, "control", CONTROL_PAYLOAD, controls,
                                        sizeof(controls)));
    example_check(nx_ip_create(&ip, WCH_NETX_NAME, WCH_NETX_ADDRESS, WCH_NETX_MASK, &pool,
                               wch_netx_driver, ip_stack, sizeof(ip_stack), 3));
    example_check(nx_ip_auxiliary_packet_pool_set(&ip, &control_pool));
    example_check(nx_arp_enable(&ip, arp_cache, sizeof(arp_cache)));
    example_check(nx_icmp_enable(&ip));
    example_check(nx_udp_enable(&ip));
    example_check(nx_tcp_enable(&ip));
    example_check(nx_udp_socket_create(&ip, &echo_socket, "echo", NX_IP_NORMAL, NX_DONT_FRAGMENT,
                                       NX_IP_TIME_TO_LIVE, UDP_DEPTH));
    example_check(nx_udp_socket_bind(&echo_socket, ECHO_PORT, NX_NO_WAIT));
    example_check(tx_thread_create(&server, "tcp", tcp_entry, 0, tcp_stack, sizeof(tcp_stack), 5, 5,
                                   TX_NO_TIME_SLICE, TX_AUTO_START));

    const ULONG interval = TX_TIMER_TICKS_PER_SECOND / 100;
    ULONG last = tx_time_get() - interval;
    for (;;)
    {
        ULONG elapsed = tx_time_get() - last;
        if (elapsed >= interval)
        {
            ULONG link;
            last = tx_time_get();
            example_check(nx_ip_driver_direct_command(&ip, WCH_NETX_POLL, &link));
            continue;
        }
        NX_PACKET *packet;
        UINT status = nx_udp_socket_receive(&echo_socket, &packet, interval - elapsed);
        if (status == NX_SUCCESS)
            echo_datagram(packet);
        else if (status != NX_NO_PACKET)
            example_check(status);
    }
}

/** @brief 创建网络初始化线程，所有对象和缓冲区均为静态存储。
 *  @param first_unused_memory 未使用的 ThreadX 空闲内存区。
 */
void tx_application_define(void *first_unused_memory)
{
    (void)first_unused_memory;
    example_init();
    nx_system_initialize();
    example_check(tx_thread_create(&application, "netx", netx_entry, 0, app_stack,
                                   sizeof(app_stack), 4, 4, TX_NO_TIME_SLICE, TX_AUTO_START));
}
