/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Secure TLS 会话全生命周期示例：元数据核算、缓冲装配、握手、加密回显与 close_notify
 * 结束。
 */
#include "nx_example_common.h"
#include "nx_example_certs.h"
#include "nx_secure_tls_api.h"

#define TAG "NX_TLS_SESS"

#define TLS_DEMO_PORT 8443u
#define TLS_METADATA_SIZE 8192u
#define TLS_PACKET_BUF_SIZE 6144u
#define TLS_APP_STACK_SIZE 4096u

static TX_THREAD g_app_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_app_stack[TLS_APP_STACK_SIZE];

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

static NX_TCP_SOCKET g_tcp_server;
static NX_SECURE_TLS_SESSION g_tls_session;
static NX_SECURE_X509_CERT g_local_cert;
static _Alignas(16) UCHAR g_tls_metadata[TLS_METADATA_SIZE];
static _Alignas(16) UCHAR g_tls_pkt_buf[TLS_PACKET_BUF_SIZE];

/** @brief 通过已握手的 TLS 会话回发一段明文数据，严格遵守发送包所有权。 */
static UINT tls_send_reply(const UCHAR *data, ULONG len)
{
    NX_PACKET *tx_pkt = NX_NULL;
    UINT status =
        nx_secure_tls_packet_allocate(&g_tls_session, &g_pool, &tx_pkt, example_ms_to_ticks(2000u));
    if (status != NX_SUCCESS)
    {
        return status;
    }

    status = nx_packet_data_append(tx_pkt, (VOID *)(uintptr_t)data, len, &g_pool,
                                   example_ms_to_ticks(2000u));
    if (status == NX_SUCCESS)
    {
        status = nx_secure_tls_session_send(&g_tls_session, tx_pkt, example_ms_to_ticks(3000u));
    }
    if (status != NX_SUCCESS)
    {
        EXAMPLE_CHECK(nx_packet_release(tx_pkt));
    }
    return status;
}

/** @brief 分块回显整个接收包链。由调用方在返回后统一释放接收包。 */
static UINT tls_echo_packet(NX_PACKET *packet)
{
    UCHAR plain[256];
    ULONG offset = 0u;
    while (offset < packet->nx_packet_length)
    {
        ULONG remaining = packet->nx_packet_length - offset;
        ULONG take = remaining < sizeof(plain) ? remaining : (ULONG)sizeof(plain);
        ULONG copied = 0u;
        UINT status = nx_packet_data_extract_offset(packet, offset, plain, take, &copied);
        if (status != NX_SUCCESS || copied != take)
        {
            return status != NX_SUCCESS ? status : NX_SIZE_ERROR;
        }
        status = tls_send_reply(plain, copied);
        if (status != NX_SUCCESS)
        {
            return status;
        }
        offset += copied;
    }
    return NX_SUCCESS;
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char ip_str[20];

    nx_secure_tls_initialize();

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "tls_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "tls_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_tcp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    /* 1. 先计算所选加密套件所需的最小元数据字节数，再创建 TLS 会话。 */
    ULONG required_meta = 0u;
    EXAMPLE_CHECK(nx_secure_tls_metadata_size_calculate(&nx_example_tls_crypto, &required_meta));
    EXAMPLE_LOG_INFO(TAG, "TLS metadata required=%lu B (allocated=%lu B)", required_meta,
                     (ULONG)sizeof(g_tls_metadata));
    EXAMPLE_ASSERT(required_meta <= sizeof(g_tls_metadata));

    EXAMPLE_CHECK(nx_secure_tls_session_create(&g_tls_session, &nx_example_tls_crypto,
                                               g_tls_metadata, sizeof(g_tls_metadata)));

    /* 2. 配置 P-256 椭圆曲线、TLS 记录重组缓冲区、时间源与本地服务端证书/私钥。 */
    EXAMPLE_CHECK(nx_secure_tls_ecc_initialize(&g_tls_session, nx_example_ecc_groups, 1u,
                                               nx_example_ecc_curves));
    EXAMPLE_CHECK(nx_secure_tls_session_packet_buffer_set(&g_tls_session, g_tls_pkt_buf,
                                                          sizeof(g_tls_pkt_buf)));
    EXAMPLE_CHECK(nx_secure_tls_session_time_function_set(&g_tls_session, nx_example_tls_time_get));
    EXAMPLE_CHECK(nx_secure_x509_certificate_initialize(
        &g_local_cert, (UCHAR *)(uintptr_t)nx_example_server_cert_der,
        (USHORT)sizeof(nx_example_server_cert_der), NX_NULL, 0u, nx_example_server_key_der,
        (USHORT)sizeof(nx_example_server_key_der), NX_SECURE_X509_KEY_TYPE_EC_DER));
    EXAMPLE_CHECK(nx_secure_tls_local_certificate_add(&g_tls_session, &g_local_cert));

    /* 3. 创建并监听底层 TCP 端口 8443。 */
    EXAMPLE_CHECK(nx_tcp_socket_create(&g_ip, &g_tcp_server, "tls_echo_tcp", NX_IP_NORMAL,
                                       NX_DONT_FRAGMENT, NX_IP_TIME_TO_LIVE, NX_EX_TCP_WINDOW,
                                       NX_NULL, NX_NULL));
    EXAMPLE_CHECK(nx_tcp_server_socket_listen(&g_ip, TLS_DEMO_PORT, &g_tcp_server, 2u, NX_NULL));

    nx_example_format_ipv4(NX_EX_LOCAL_IP, ip_str, sizeof(ip_str));
    EXAMPLE_LOG_INFO(TAG, "TLS 1.2 echo server ready on %s:%u", ip_str, TLS_DEMO_PORT);

    ULONG sessions = 0u;
    for (;;)
    {
        (void)nx_example_link_poll(&g_ip, NULL);
        UINT acc_rc = nx_tcp_server_socket_accept(&g_tcp_server, example_ms_to_ticks(200u));
        if (acc_rc == NX_NO_PACKET || acc_rc == NX_NOT_CONNECTED)
        {
            example_platform_heartbeat(sessions);
            continue;
        }
        if (acc_rc == NX_SUCCESS)
        {
            /* 4. 在已连接的 TCP 套接字上执行 TLS 握手。 */
            UINT hs_rc = nx_secure_tls_session_start(&g_tls_session, &g_tcp_server,
                                                     example_ms_to_ticks(5000u));
            if (hs_rc == NX_SUCCESS)
            {
                ++sessions;
                EXAMPLE_LOG_INFO(TAG, "TLS session #%lu handshake OK", sessions);

                /* 5. 收发加密应用数据，直到对端发送 close_notify 或超时关闭。 */
                for (;;)
                {
                    (void)nx_example_link_poll(&g_ip, NULL);
                    NX_PACKET *rx_pkt = NX_NULL;
                    UINT rx_rc = nx_secure_tls_session_receive(&g_tls_session, &rx_pkt,
                                                               example_ms_to_ticks(5000u));
                    if (rx_rc != NX_SUCCESS)
                    {
                        if (rx_rc == NX_SECURE_TLS_ALERT_RECEIVED)
                        {
                            UINT level = 0u;
                            UINT value = 0u;
                            (void)nx_secure_tls_session_alert_value_get(&g_tls_session, &level,
                                                                        &value);
                            EXAMPLE_LOG_INFO(TAG, "TLS alert received level=%u value=%u", level,
                                             value);
                        }
                        break;
                    }

                    UINT tx_rc = tls_echo_packet(rx_pkt);
                    EXAMPLE_CHECK(nx_packet_release(rx_pkt));
                    if (tx_rc != NX_SUCCESS)
                    {
                        EXAMPLE_LOG_WARN(TAG, "TLS echo failed=0x%x", tx_rc);
                        break;
                    }
                    example_platform_heartbeat(sessions);
                }
            }
            else
            {
                EXAMPLE_LOG_WARN(TAG, "TLS handshake failed=0x%x", hs_rc);
            }

            /* 6. 发送 close_notify 优雅结束 TLS 会话，随后复位会话以便下一次连接复用。 */
            (void)nx_secure_tls_session_end(&g_tls_session, example_ms_to_ticks(1000u));
            (void)nx_secure_tls_session_reset(&g_tls_session);
        }

        (void)nx_tcp_socket_disconnect(&g_tcp_server, example_ms_to_ticks(1000u));
        EXAMPLE_CHECK(nx_tcp_server_socket_unaccept(&g_tcp_server));
        UINT relisten_rc = nx_tcp_server_socket_relisten(&g_ip, TLS_DEMO_PORT, &g_tcp_server);
        if (relisten_rc != NX_SUCCESS && relisten_rc != NX_CONNECTION_PENDING)
        {
            EXAMPLE_CHECK(relisten_rc);
        }
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_tls_sess", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
