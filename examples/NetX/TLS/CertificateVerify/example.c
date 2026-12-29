/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Secure X.509 证书解析、主机名/用途自检、信任根注册与自定义验证回调示例。
 */
#include "nx_example_common.h"
#include "nx_example_certs.h"
#include "nx_secure_tls_api.h"

#define TAG "NX_TLS_CERT"

#define TLS_VERIFY_PORT 8443u
#define TLS_METADATA_SIZE 8192u
#define TLS_PACKET_BUF_SIZE 4096u
#define TLS_REMOTE_CERT_BUF_SIZE 1024u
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

static NX_TCP_SOCKET g_client_socket;
static NX_SECURE_TLS_SESSION g_tls_session;
static NX_SECURE_X509_CERT g_ca_cert;
static NX_SECURE_X509_CERT g_leaf_cert;
static NX_SECURE_X509_CERT g_remote_cert;
static NX_SECURE_X509_DNS_NAME g_sni_name;
static _Alignas(16) UCHAR g_tls_metadata[TLS_METADATA_SIZE];
static _Alignas(16) UCHAR g_tls_pkt_buf[TLS_PACKET_BUF_SIZE];
static _Alignas(4) UCHAR g_remote_cert_buf[TLS_REMOTE_CERT_BUF_SIZE];

/** @brief 自定义对端证书验证回调：在 CA 签名链验证通过后追加检查主机名（CN/SAN）与 EKU。 */
static ULONG cert_verify_callback(NX_SECURE_TLS_SESSION *session, NX_SECURE_X509_CERT *certificate)
{
    EXAMPLE_UNUSED(session);

    /* 1. 打印服务端证书的 Common Name。 */
    CHAR cn_buf[64];
    USHORT cn_len =
        certificate->nx_secure_x509_distinguished_name.nx_secure_x509_common_name_length;
    if (cn_len >= sizeof(cn_buf))
    {
        cn_len = (USHORT)(sizeof(cn_buf) - 1u);
    }
    if (certificate->nx_secure_x509_distinguished_name.nx_secure_x509_common_name != NX_NULL)
    {
        memcpy(cn_buf, certificate->nx_secure_x509_distinguished_name.nx_secure_x509_common_name,
               cn_len);
        cn_buf[cn_len] = '\0';
    }
    else
    {
        cn_buf[0] = '\0';
    }
    EXAMPLE_LOG_INFO(TAG, "verify callback peer CN=%s", cn_buf);

    /* 2. 校验对端证书是否匹配预期 DNS 主机名（CN 或 SubjectAltName）。 */
    UINT dns_rc =
        nx_secure_x509_common_name_dns_check(certificate, (const UCHAR *)NX_EXAMPLE_CERT_DNS_NAME,
                                             (UINT)(sizeof(NX_EXAMPLE_CERT_DNS_NAME) - 1u));
    if (dns_rc != NX_SUCCESS)
    {
        EXAMPLE_LOG_ERR(TAG, "hostname mismatch (rc=0x%x)", dns_rc);
        return dns_rc;
    }

    /* 3. 校验扩展密钥用途（Extended Key Usage）包含 serverAuth。 */
    UINT eku_rc = nx_secure_x509_extended_key_usage_extension_parse(
        certificate, NX_SECURE_TLS_X509_TYPE_PKIX_KP_SERVER_AUTH);
    if (eku_rc != NX_SUCCESS)
    {
        EXAMPLE_LOG_ERR(TAG, "missing serverAuth EKU (rc=0x%x)", eku_rc);
        return eku_rc;
    }

    EXAMPLE_LOG_INFO(TAG, "peer certificate DNS + EKU verification PASSED");
    return NX_SUCCESS;
}

/** @brief 本地离线演示 X.509 证书加载、DNS 匹配/拒绝测试与 KeyUsage/EKU 扩展解析。 */
static void run_local_x509_self_test(void)
{
    EXAMPLE_CHECK(nx_secure_x509_certificate_initialize(
        &g_ca_cert, (UCHAR *)(uintptr_t)nx_example_ca_cert_der,
        (USHORT)sizeof(nx_example_ca_cert_der), NX_NULL, 0u, NX_NULL, 0u,
        NX_SECURE_X509_KEY_TYPE_NONE));

    EXAMPLE_CHECK(nx_secure_x509_certificate_initialize(
        &g_leaf_cert, (UCHAR *)(uintptr_t)nx_example_server_cert_der,
        (USHORT)sizeof(nx_example_server_cert_der), NX_NULL, 0u, nx_example_server_key_der,
        (USHORT)sizeof(nx_example_server_key_der), NX_SECURE_X509_KEY_TYPE_EC_DER));

    /* 验证合法主机名通过、错误主机名被拒绝。 */
    EXAMPLE_CHECK(
        nx_secure_x509_common_name_dns_check(&g_leaf_cert, (const UCHAR *)NX_EXAMPLE_CERT_DNS_NAME,
                                             (UINT)(sizeof(NX_EXAMPLE_CERT_DNS_NAME) - 1u)));
    static const UCHAR bad_host[] = "untrusted.example.org";
    EXAMPLE_CHECK_STATUS(
        nx_secure_x509_common_name_dns_check(&g_leaf_cert, bad_host, (UINT)(sizeof(bad_host) - 1u)),
        NX_SECURE_X509_CERTIFICATE_DNS_MISMATCH);

    /* 解析 KeyUsage 与 ExtendedKeyUsage 扩展字段并断言。 */
    USHORT key_usage = 0u;
    EXAMPLE_CHECK(nx_secure_x509_key_usage_extension_parse(&g_leaf_cert, &key_usage));
    EXAMPLE_ASSERT((key_usage & NX_SECURE_X509_KEY_USAGE_DIGITAL_SIGNATURE) != 0u);
    EXAMPLE_CHECK(nx_secure_x509_extended_key_usage_extension_parse(
        &g_leaf_cert, NX_SECURE_TLS_X509_TYPE_PKIX_KP_SERVER_AUTH));

    EXAMPLE_LOG_INFO(TAG, "local X.509 self-test PASSED (key_usage=0x%04x)", (unsigned)key_usage);
}

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char peer_str[20];

    nx_secure_tls_initialize();
    run_local_x509_self_test();

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "cert_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "cert_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_tcp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    /* 配置客户端 TLS 会话：注册根 CA 信任锚点 + 对端证书接收缓冲 + 自定义验证回调。 */
    EXAMPLE_CHECK(nx_secure_tls_session_create(&g_tls_session, &nx_example_tls_crypto,
                                               g_tls_metadata, sizeof(g_tls_metadata)));
    EXAMPLE_CHECK(nx_secure_tls_ecc_initialize(&g_tls_session, nx_example_ecc_groups, 1u,
                                               nx_example_ecc_curves));
    EXAMPLE_CHECK(nx_secure_tls_session_packet_buffer_set(&g_tls_session, g_tls_pkt_buf,
                                                          sizeof(g_tls_pkt_buf)));
    EXAMPLE_CHECK(nx_secure_tls_session_time_function_set(&g_tls_session, nx_example_tls_time_get));
    EXAMPLE_CHECK(nx_secure_tls_remote_certificate_allocate(
        &g_tls_session, &g_remote_cert, g_remote_cert_buf, sizeof(g_remote_cert_buf)));
    EXAMPLE_CHECK(nx_secure_tls_trusted_certificate_add(&g_tls_session, &g_ca_cert));
    EXAMPLE_CHECK(
        nx_secure_tls_session_certificate_callback_set(&g_tls_session, cert_verify_callback));
    EXAMPLE_CHECK(
        nx_secure_x509_dns_name_initialize(&g_sni_name, (const UCHAR *)NX_EXAMPLE_CERT_DNS_NAME,
                                           (USHORT)(sizeof(NX_EXAMPLE_CERT_DNS_NAME) - 1u)));
    EXAMPLE_CHECK(nx_secure_tls_session_sni_extension_set(&g_tls_session, &g_sni_name));

    nx_example_format_ipv4(NX_EX_PEER_IP, peer_str, sizeof(peer_str));

    ULONG round = 0u;
    for (;;)
    {
        ULONG link_up = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &link_up);
        if (link_up != NX_FALSE)
        {
            ++round;
            EXAMPLE_CHECK(nx_tcp_socket_create(&g_ip, &g_client_socket, "cert_cli", NX_IP_NORMAL,
                                               NX_DONT_FRAGMENT, NX_IP_TIME_TO_LIVE,
                                               NX_EX_TCP_WINDOW, NX_NULL, NX_NULL));
            EXAMPLE_CHECK(nx_tcp_client_socket_bind(&g_client_socket, NX_ANY_PORT,
                                                    example_ms_to_ticks(1000u)));

            UINT rc = nx_tcp_client_socket_connect(&g_client_socket, NX_EX_PEER_IP, TLS_VERIFY_PORT,
                                                   example_ms_to_ticks(2500u));
            if (rc == NX_SUCCESS)
            {
                rc = nx_secure_tls_session_start(&g_tls_session, &g_client_socket,
                                                 example_ms_to_ticks(5000u));
                EXAMPLE_LOG_INFO(TAG, "round=%lu TLS connect %s:%u verify result=0x%x", round,
                                 peer_str, TLS_VERIFY_PORT, rc);
                (void)nx_secure_tls_session_end(&g_tls_session, example_ms_to_ticks(1000u));
                (void)nx_secure_tls_session_reset(&g_tls_session);
            }
            else
            {
                EXAMPLE_LOG_WARN(TAG, "round=%lu TCP connect %s:%u failed=%s", round, peer_str,
                                 TLS_VERIFY_PORT, nx_example_status_str(rc));
            }

            (void)nx_tcp_socket_disconnect(&g_client_socket, example_ms_to_ticks(500u));
            (void)nx_tcp_client_socket_unbind(&g_client_socket);
            EXAMPLE_CHECK(nx_tcp_socket_delete(&g_client_socket));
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

    return tx_thread_create(&g_app_thread, "nx_tls_cert", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
