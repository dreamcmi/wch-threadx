/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo TCP 多套接字多连接并发监听与事件驱动服务示例。
 */
#include "nx_example_common.h"

#define TAG "NX_TCP_MULTI"

#ifndef TCP_MULTI_PORT
#define TCP_MULTI_PORT 5008u
#endif

#define MAX_CONNS 3u

/* 事件位定义：bit0 表示新连接请求，bit1 表示数据可读，bit2 表示对端断开。 */
#define EVT_LISTEN 0x01UL
#define EVT_RECEIVE 0x02UL
#define EVT_DISCONNECT 0x04UL
#define EVT_ALL (EVT_LISTEN | EVT_RECEIVE | EVT_DISCONNECT)

typedef enum
{
    SLOT_IDLE = 0,
    SLOT_LISTENING,
    SLOT_ACCEPTING,
    SLOT_CONNECTED
} conn_state_t;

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

static TX_EVENT_FLAGS_GROUP g_srv_events;
static NX_TCP_SOCKET g_sockets[MAX_CONNS];
static conn_state_t g_states[MAX_CONNS];
static NX_PACKET *g_pending[MAX_CONNS];
static ULONG g_wait_start[MAX_CONNS];

/** @brief 监听回调：IP 线程收到 SYN 时唤醒服务线程接管连接并切换空闲槽位继续监听。 */
static VOID on_listen_request(NX_TCP_SOCKET *socket_ptr, UINT port)
{
    EXAMPLE_UNUSED(socket_ptr);
    EXAMPLE_UNUSED(port);
    (void)tx_event_flags_set(&g_srv_events, EVT_LISTEN, TX_OR);
}

/** @brief 数据到达或发送窗口更新时唤醒服务线程，避免在回调中执行收发。 */
static VOID on_io_ready(NX_TCP_SOCKET *socket_ptr)
{
    EXAMPLE_UNUSED(socket_ptr);
    (void)tx_event_flags_set(&g_srv_events, EVT_RECEIVE, TX_OR);
}

/** @brief 对端断开回调：通知服务线程清理并回收该槽位。 */
static VOID on_disconnect(NX_TCP_SOCKET *socket_ptr)
{
    EXAMPLE_UNUSED(socket_ptr);
    (void)tx_event_flags_set(&g_srv_events, EVT_DISCONNECT, TX_OR);
}

/** @brief 查找当前是否存在正在监听端口的槽位；若无则选取一个空闲槽位执行 relisten。 */
static void ensure_listener_active(void)
{
    for (UINT i = 0u; i < MAX_CONNS; ++i)
    {
        if (g_states[i] == SLOT_LISTENING)
        {
            return;
        }
    }
    for (UINT i = 0u; i < MAX_CONNS; ++i)
    {
        if (g_states[i] == SLOT_IDLE)
        {
            UINT rc = nx_tcp_server_socket_relisten(&g_ip, TCP_MULTI_PORT, &g_sockets[i]);
            if (rc == NX_SUCCESS || rc == NX_CONNECTION_PENDING)
            {
                g_states[i] = SLOT_LISTENING;
                if (rc == NX_CONNECTION_PENDING)
                {
                    (void)tx_event_flags_set(&g_srv_events, EVT_LISTEN, TX_OR);
                }
                EXAMPLE_LOG_INFO(TAG, "slot %u now listening on port %u", i, TCP_MULTI_PORT);
            }
            else
            {
                EXAMPLE_LOG_WARN(TAG, "slot %u relisten failed=0x%x", i, rc);
            }
            return;
        }
    }
}

/** @brief 关闭并回收指定槽位，随后确保端口继续保持监听。 */
static void close_slot(UINT idx)
{
    if (g_pending[idx] != NX_NULL)
    {
        EXAMPLE_CHECK(nx_packet_release(g_pending[idx]));
        g_pending[idx] = NX_NULL;
    }
    /* 正常断开短暂等待 FIN 应答，未完成握手的槽位直接撤销。 */
    ULONG wait = g_states[idx] == SLOT_CONNECTED ? example_ms_to_ticks(20u) : NX_NO_WAIT;
    (void)nx_tcp_socket_disconnect(&g_sockets[idx], wait);
    EXAMPLE_CHECK(nx_tcp_server_socket_unaccept(&g_sockets[idx]));
    g_states[idx] = SLOT_IDLE;
    EXAMPLE_LOG_INFO(TAG, "slot %u closed and returned to pool", idx);
    ensure_listener_active();
}

/** @brief SYN 已将当前套接字从监听队列摘下。非阻塞启动握手，立即补上空闲监听槽。 */
static void begin_accept(void)
{
    for (UINT i = 0u; i < MAX_CONNS; ++i)
    {
        if (g_states[i] != SLOT_LISTENING)
        {
            continue;
        }
        UINT status = nx_tcp_server_socket_accept(&g_sockets[i], NX_NO_WAIT);
        if (status == NX_IN_PROGRESS || status == NX_SUCCESS)
        {
            g_states[i] = SLOT_ACCEPTING;
            g_wait_start[i] = tx_time_get();
            ensure_listener_active();
        }
        else
        {
            EXAMPLE_LOG_WARN(TAG, "slot %u accept failed=0x%x", i, status);
            close_slot(i);
        }
        break;
    }
}

/** @brief 跟踪未完成握手。超时、撤销或复位后重新回收槽位并恢复监听。 */
static void poll_accept(UINT idx)
{
    ULONG state = 0u;
    EXAMPLE_CHECK(nx_tcp_socket_info_get(&g_sockets[idx], NX_NULL, NX_NULL, NX_NULL, NX_NULL,
                                         NX_NULL, NX_NULL, NX_NULL, &state, NX_NULL, NX_NULL,
                                         NX_NULL));
    if (state == NX_TCP_ESTABLISHED || state == NX_TCP_CLOSE_WAIT)
    {
        g_states[idx] = SLOT_CONNECTED;
        ULONG peer_ip = 0u;
        ULONG peer_port = 0u;
        char peer_str[20];
        (void)nx_tcp_socket_peer_info_get(&g_sockets[idx], &peer_ip, &peer_port);
        nx_example_format_ipv4(peer_ip, peer_str, sizeof(peer_str));
        EXAMPLE_LOG_INFO(TAG, "slot %u connected: %s:%lu", idx, peer_str, peer_port);
    }
    else if (state != NX_TCP_SYN_RECEIVED ||
             example_timeout_expired(g_wait_start[idx], tx_time_get(), example_ms_to_ticks(200u)))
    {
        EXAMPLE_LOG_WARN(TAG, "slot %u accept cancelled or timed out (state=%lu)", idx, state);
        close_slot(idx);
    }
}

/** @brief 每轮每路最多回显一个包。发送受阻时仅保留当前未发数据，其他槽位继续运行。 */
static UINT echo_one(UINT idx)
{
    if (g_pending[idx] == NX_NULL)
    {
        NX_PACKET *packet = NX_NULL;
        UINT status = nx_tcp_socket_receive(&g_sockets[idx], &packet, NX_NO_WAIT);
        if (status == NX_NO_PACKET)
        {
            return 0u;
        }
        if (status != NX_SUCCESS)
        {
            close_slot(idx);
            return 0u;
        }
        g_pending[idx] = packet;
        g_wait_start[idx] = tx_time_get();
    }

    UINT status = nx_tcp_socket_send(&g_sockets[idx], g_pending[idx], NX_NO_WAIT);
    if (status == NX_SUCCESS)
    {
        g_pending[idx] = NX_NULL;
        /* 同一通知可能对应多个包，下一轮再读，避免独占服务线程。 */
        (void)tx_event_flags_set(&g_srv_events, EVT_RECEIVE, TX_OR);
        return 1u;
    }
    if ((status == NX_WINDOW_OVERFLOW || status == NX_TX_QUEUE_DEPTH || status == NX_NO_PACKET) &&
        !example_timeout_expired(g_wait_start[idx], tx_time_get(), example_ms_to_ticks(500u)))
    {
        return 0u;
    }
    EXAMPLE_LOG_WARN(TAG, "slot %u echo failed=0x%x", idx, status);
    close_slot(idx);
    return 0u;
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char ip_str[20];

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "multi_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "multi_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_tcp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    /* 预先创建 MAX_CONNS 个套接字，所有套接字共享同一服务端口的并发连接池。 */
    for (UINT i = 0u; i < MAX_CONNS; ++i)
    {
        EXAMPLE_CHECK(nx_tcp_socket_create(&g_ip, &g_sockets[i], "multi_sock", NX_IP_NORMAL,
                                           NX_DONT_FRAGMENT, NX_IP_TIME_TO_LIVE, NX_EX_TCP_WINDOW,
                                           NX_NULL, on_disconnect));
        EXAMPLE_CHECK(nx_tcp_socket_receive_notify(&g_sockets[i], on_io_ready));
        EXAMPLE_CHECK(nx_tcp_socket_window_update_notify_set(&g_sockets[i], on_io_ready));
        g_states[i] = SLOT_IDLE;
    }

    /* 首个槽位启动端口监听，排队深度允许容纳多余 SYN 等待空槽位。 */
    EXAMPLE_CHECK(nx_tcp_server_socket_listen(&g_ip, TCP_MULTI_PORT, &g_sockets[0], MAX_CONNS,
                                              on_listen_request));
    g_states[0] = SLOT_LISTENING;

    nx_example_format_ipv4(NX_EX_LOCAL_IP, ip_str, sizeof(ip_str));
    EXAMPLE_LOG_INFO(TAG, "multi-connection TCP server ready at %s:%u (max=%u)", ip_str,
                     TCP_MULTI_PORT, MAX_CONNS);

    ULONG total_packets = 0u;
    for (;;)
    {
        (void)nx_example_link_poll(&g_ip, NULL);

        ULONG flags = 0u;
        UINT wait_rc = tx_event_flags_get(&g_srv_events, EVT_ALL, TX_OR_CLEAR, &flags,
                                          example_ms_to_ticks(20u));
        if (wait_rc != TX_SUCCESS && wait_rc != TX_NO_EVENTS)
        {
            EXAMPLE_CHECK(wait_rc);
        }

        if (wait_rc == TX_SUCCESS && (flags & EVT_LISTEN) != 0u)
        {
            begin_accept();
        }

        /* 无事件时也要推进握手、重试待发包和处理超时。 */
        for (UINT i = 0u; i < MAX_CONNS; ++i)
        {
            if (g_states[i] == SLOT_ACCEPTING)
            {
                poll_accept(i);
            }
            if (g_states[i] == SLOT_CONNECTED)
            {
                total_packets += echo_one(i);
            }
        }
        ensure_listener_active();
        example_platform_heartbeat(total_packets);
    }
}

UINT example_init(void)
{
    nx_system_initialize();
    EXAMPLE_CHECK(tx_event_flags_create(&g_srv_events, "tcp_multi_evts"));

    return tx_thread_create(&g_app_thread, "nx_tcp_multi", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
