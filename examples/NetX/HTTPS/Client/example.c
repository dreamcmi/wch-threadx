/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo HTTPS Client 示例：通过 NetX Secure TLS 1.2 发起加密 GET 请求并验证服务端证书。
 */
#include "nx_example_common.h"
#include "nx_example_certs.h"
#include "nx_web_http_client.h"
#include "nx_secure_tls_api.h"

#define TAG "NX_HTTPS_CLI"

#define TLS_METADATA_SIZE 8192u
#define TLS_PACKET_BUF_SIZE 4096u
#define TLS_REMOTE_CERT_BUF_SIZE 1024u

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

static NX_WEB_HTTP_CLIENT g_https_client;
static _Alignas(16) UCHAR g_tls_metadata[TLS_METADATA_SIZE];
static _Alignas(16) UCHAR g_tls_pkt_buf[TLS_PACKET_BUF_SIZE];
static _Alignas(4) UCHAR g_remote_cert_buf[TLS_REMOTE_CERT_BUF_SIZE];
static NX_SECURE_X509_CERT g_trusted_ca;
static NX_SECURE_X509_CERT g_remote_cert;
static NX_SECURE_X509_DNS_NAME g_sni_name;

/** @brief HTTPS 客户端 TLS 握手前配置回调：装载 P-256 套件、测试根 CA 与 SNI。 */
static UINT https_tls_setup_cb(NX_WEB_HTTP_CLIENT *client_ptr, NX_SECURE_TLS_SESSION *tls_session)
{
    EXAMPLE_UNUSED(client_ptr);

    UINT status = nx_secure_tls_session_create(tls_session, &nx_example_tls_crypto, g_tls_metadata,
                                               sizeof(g_tls_metadata));
    if (status != NX_SUCCESS)
    {
        return status;
    }

    status =
        nx_secure_tls_ecc_initialize(tls_session, nx_example_ecc_groups, 1u, nx_example_ecc_curves);
    if (status == NX_SUCCESS)
    {
        status = nx_secure_tls_session_packet_buffer_set(tls_session, g_tls_pkt_buf,
                                                         sizeof(g_tls_pkt_buf));
    }
    if (status == NX_SUCCESS)
    {
        status = nx_secure_tls_session_time_function_set(tls_session, nx_example_tls_time_get);
    }
    if (status == NX_SUCCESS)
    {
        status = nx_secure_tls_remote_certificate_allocate(
            tls_session, &g_remote_cert, g_remote_cert_buf, sizeof(g_remote_cert_buf));
    }
    if (status == NX_SUCCESS)
    {
        status = nx_secure_x509_certificate_initialize(
            &g_trusted_ca, (UCHAR *)(uintptr_t)nx_example_ca_cert_der,
            (USHORT)sizeof(nx_example_ca_cert_der), NX_NULL, 0u, NX_NULL, 0u,
            NX_SECURE_X509_KEY_TYPE_NONE);
    }
    if (status == NX_SUCCESS)
    {
        status = nx_secure_tls_trusted_certificate_add(tls_session, &g_trusted_ca);
    }
    if (status == NX_SUCCESS)
    {
        status =
            nx_secure_x509_dns_name_initialize(&g_sni_name, (const UCHAR *)NX_EXAMPLE_CERT_DNS_NAME,
                                               (USHORT)(sizeof(NX_EXAMPLE_CERT_DNS_NAME) - 1u));
    }
    if (status == NX_SUCCESS)
    {
        status = nx_secure_tls_session_sni_extension_set(tls_session, &g_sni_name);
    }
    return status;
}

/** @brief 核对 GET 终止状态及正文长度。分块编码由 NetX 解析各块和结束标记。 */
static void receive_response(ULONG round)
{
    ULONG total = 0u;
    ULONG expected = 0u;
    UINT first = NX_TRUE;
    UINT status;
    do
    {
        NX_PACKET *packet = NX_NULL;
        status = nx_web_http_client_response_body_get(&g_https_client, &packet,
                                                      example_ms_to_ticks(3000u));
        /* 错误状态下协议栈自行回收无效包。GET_DONE 仍可能携带最后一段正文。 */
        if (status != NX_SUCCESS && status != NX_WEB_HTTP_GET_DONE)
        {
            EXAMPLE_LOG_WARN(TAG, "round=%lu HTTPS read failed (0x%x, %lu B)", round, status,
                             total);
            return;
        }
        if (first != NX_FALSE)
        {
            if (g_https_client.nx_web_http_client_response_chunked == NX_FALSE)
            {
                expected = g_https_client.nx_web_http_client_total_receive_bytes;
            }
            first = NX_FALSE;
        }
        if (packet != NX_NULL)
        {
            ULONG length = packet->nx_packet_length;
            EXAMPLE_CHECK(nx_packet_release(packet));
            if (total + length < total)
            {
                EXAMPLE_LOG_WARN(TAG, "round=%lu HTTPS body too large", round);
                return;
            }
            total += length;
        }
    } while (status == NX_SUCCESS);

    if (expected != 0u && total != expected)
    {
        EXAMPLE_LOG_WARN(TAG, "round=%lu HTTPS length mismatch (%lu/%lu B)", round, total,
                         expected);
    }
    else if (total == 0u)
    {
        EXAMPLE_LOG_WARN(TAG, "round=%lu HTTPS empty response", round);
    }
    else
    {
        EXAMPLE_LOG_INFO(TAG, "round=%lu HTTPS response received (%lu B)", round, total);
    }
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char peer_str[20];

    nx_secure_tls_initialize();

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "https_cli_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "https_cli_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_tcp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    NXD_ADDRESS server_ip;
    server_ip.nxd_ip_version = NX_IP_VERSION_V4;
    server_ip.nxd_ip_address.v4 = NX_EX_PEER_IP;
    nx_example_format_ipv4(NX_EX_PEER_IP, peer_str, sizeof(peer_str));

    ULONG round = 0u;
    for (;;)
    {
        ULONG link_up = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &link_up);
        if (link_up != NX_FALSE)
        {
            ++round;
            EXAMPLE_CHECK(nx_web_http_client_create(&g_https_client, "wch_https_cli", &g_ip,
                                                    &g_pool, NX_EX_TCP_WINDOW));

            EXAMPLE_LOG_INFO(TAG, "round=%lu HTTPS GET https://%s:%u/", round, peer_str,
                             NX_WEB_HTTPS_SERVER_PORT);
            UINT rc = nx_web_http_client_get_secure_start(
                &g_https_client, &server_ip, NX_WEB_HTTPS_SERVER_PORT, "/",
                NX_EXAMPLE_CERT_DNS_NAME, NX_NULL, NX_NULL, https_tls_setup_cb,
                example_ms_to_ticks(5000u));
            if (rc == NX_SUCCESS)
            {
                receive_response(round);
            }
            else
            {
                EXAMPLE_LOG_WARN(TAG, "round=%lu HTTPS GET failed (0x%x)", round, rc);
            }

            EXAMPLE_CHECK(nx_web_http_client_delete(&g_https_client));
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

    return tx_thread_create(&g_app_thread, "nx_https_cli", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
