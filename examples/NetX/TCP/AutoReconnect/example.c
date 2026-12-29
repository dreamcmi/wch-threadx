/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo TCP 客户端断线检测、套接字清理与指数退避自动重连示例。
 */
#include "nx_example_common.h"

#define TAG "NX_TCP_RECON"

#ifndef TCP_RECON_SERVER_PORT
#define TCP_RECON_SERVER_PORT 5007u
#endif

#define BACKOFF_INIT_MS 1000u
#define BACKOFF_MAX_MS 16000u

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
static NX_TCP_SOCKET g_client_socket;

static volatile UINT g_peer_disconnected = NX_FALSE;

/** @brief 远端发送 FIN/RST 触发断线回调，仅置位状态标志供主循环安全回收重连。 */
static VOID on_socket_disconnect(NX_TCP_SOCKET *socket_ptr)
{
    EXAMPLE_UNUSED(socket_ptr);
    g_peer_disconnected = NX_TRUE;
}

/** @brief 指数退避等待期间持续轮询 PHY 链路，避免退避休眠阻塞链路恢复检测。 */
static void sleep_with_link_poll(ULONG duration_ms)
{
    ULONG start = tx_time_get();
    ULONG wait_ticks = example_ms_to_ticks(duration_ms);
    while (!example_timeout_expired(start, tx_time_get(), wait_ticks))
    {
        (void)nx_example_link_poll(&g_ip, NULL);
        (void)tx_thread_sleep(example_ms_to_ticks(20u));
    }
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char peer_str[20];
    nx_example_format_ipv4(NX_EX_PEER_IP, peer_str, sizeof(peer_str));

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "recon_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "recon_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_tcp_enable(&g_ip));

    ULONG backoff_ms = BACKOFF_INIT_MS;
    ULONG attempts = 0u;
    ULONG heartbeats_sent = 0u;

    for (;;)
    {
        ULONG link_up = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &link_up);
        if (link_up == NX_FALSE)
        {
            EXAMPLE_LOG_WARN(TAG, "link down, waiting before connect...");
            sleep_with_link_poll(1000u);
            continue;
        }

        /* 每次重连前重建并绑定干净的套接字，彻底隔离上次断线的残留状态。 */
        g_peer_disconnected = NX_FALSE;
        EXAMPLE_CHECK(nx_tcp_socket_create(&g_ip, &g_client_socket, "recon_cli", NX_IP_NORMAL,
                                           NX_DONT_FRAGMENT, NX_IP_TIME_TO_LIVE, NX_EX_TCP_WINDOW,
                                           NX_NULL, on_socket_disconnect));
        EXAMPLE_CHECK(
            nx_tcp_client_socket_bind(&g_client_socket, NX_ANY_PORT, example_ms_to_ticks(1000u)));

        ++attempts;
        EXAMPLE_LOG_INFO(TAG, "attempt #%lu connecting to %s:%u...", attempts, peer_str,
                         TCP_RECON_SERVER_PORT);
        UINT conn_rc = nx_tcp_client_socket_connect(
            &g_client_socket, NX_EX_PEER_IP, TCP_RECON_SERVER_PORT, example_ms_to_ticks(2500u));
        if (conn_rc != NX_SUCCESS)
        {
            EXAMPLE_LOG_WARN(TAG, "connect failed=%s, backoff=%lums",
                             nx_example_status_str(conn_rc), backoff_ms);
            (void)nx_tcp_socket_disconnect(&g_client_socket, example_ms_to_ticks(200u));
            (void)nx_tcp_client_socket_unbind(&g_client_socket);
            EXAMPLE_CHECK(nx_tcp_socket_delete(&g_client_socket));

            example_platform_heartbeat(attempts);
            sleep_with_link_poll(backoff_ms);
            backoff_ms = (backoff_ms * 2u <= BACKOFF_MAX_MS) ? (backoff_ms * 2u) : BACKOFF_MAX_MS;
            continue;
        }

        /* 连接成功后立即重置退避间隔，进入周期保活收发循环。 */
        backoff_ms = BACKOFF_INIT_MS;
        EXAMPLE_LOG_INFO(TAG, "connected to %s:%u (attempt #%lu)", peer_str, TCP_RECON_SERVER_PORT,
                         attempts);

        for (;;)
        {
            ULONG cur_link = NX_FALSE;
            (void)nx_example_link_poll(&g_ip, &cur_link);

            ULONG sock_state = 0u;
            (void)nx_tcp_socket_info_get(&g_client_socket, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
                                         &sock_state, NULL, NULL, NULL);
            if (cur_link == NX_FALSE || g_peer_disconnected != NX_FALSE ||
                sock_state != NX_TCP_ESTABLISHED)
            {
                EXAMPLE_LOG_WARN(TAG, "disconnect detected (link=%lu cb=%u state=%lu)", cur_link,
                                 g_peer_disconnected, sock_state);
                break;
            }

            NX_PACKET *tx_pkt = NX_NULL;
            UINT rc =
                nx_packet_allocate(&g_pool, &tx_pkt, NX_TCP_PACKET, example_ms_to_ticks(500u));
            if (rc == NX_SUCCESS)
            {
                static CHAR ping_msg[] = "PING\r\n";
                rc = nx_packet_data_append(tx_pkt, ping_msg, (ULONG)(sizeof(ping_msg) - 1u),
                                           &g_pool, example_ms_to_ticks(500u));
                if (rc == NX_SUCCESS)
                {
                    rc = nx_tcp_socket_send(&g_client_socket, tx_pkt, example_ms_to_ticks(1500u));
                }
                if (rc != NX_SUCCESS)
                {
                    EXAMPLE_CHECK(nx_packet_release(tx_pkt));
                    EXAMPLE_LOG_WARN(TAG, "send failed=%s, reconnecting",
                                     nx_example_status_str(rc));
                    break;
                }
                ++heartbeats_sent;
                example_platform_heartbeat(heartbeats_sent);
            }

            /* 尝试消费对端回包（无应答超时属正常，不触发断开）。 */
            NX_PACKET *rx_pkt = NX_NULL;
            UINT rx_rc =
                nx_tcp_socket_receive(&g_client_socket, &rx_pkt, example_ms_to_ticks(500u));
            if (rx_rc == NX_SUCCESS && rx_pkt != NX_NULL)
            {
                EXAMPLE_LOG_INFO(TAG, "rx %lu B (hb=%lu)", rx_pkt->nx_packet_length,
                                 heartbeats_sent);
                EXAMPLE_CHECK(nx_packet_release(rx_pkt));
            }
            else if (rx_rc != NX_NO_PACKET)
            {
                EXAMPLE_LOG_WARN(TAG, "rx error=%s, reconnecting", nx_example_status_str(rx_rc));
                break;
            }

            sleep_with_link_poll(1000u);
        }

        /* 彻底清理套接字后进入下一轮指数退避重连。 */
        (void)nx_tcp_socket_disconnect(&g_client_socket, example_ms_to_ticks(500u));
        (void)nx_tcp_client_socket_unbind(&g_client_socket);
        EXAMPLE_CHECK(nx_tcp_socket_delete(&g_client_socket));
        sleep_with_link_poll(backoff_ms);
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_tcp_recon", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
