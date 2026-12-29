/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief NetX Duo MQTT over TLS 加密连接示例（nxd_mqtt_client_secure_connect + P-256 X.509 校验）。
 */
#include "nx_example_common.h"
#include "nx_example_certs.h"
#include "nxd_mqtt_client.h"
#include "nx_secure_tls_api.h"

#define TAG "NX_MQTTS"

#define MQTTS_CLIENT_ID "wch-netx-tls"
#define MQTTS_TOPIC "wch/secure/telemetry"

#define TLS_METADATA_SIZE 8192u
#define TLS_PACKET_BUF_SIZE 4096u
#define TLS_REMOTE_CERT_BUF_SIZE 1024u

#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 32)
#define MQTT_TLS_STACK_SIZE 2048u
#else
#define MQTT_TLS_STACK_SIZE 4096u
#endif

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

static NXD_MQTT_CLIENT g_mqtt;
static EXAMPLE_STACK_ALIGN UCHAR g_mqtt_stack[MQTT_TLS_STACK_SIZE];

/* TLS 会话元数据、记录重组缓冲区与对端证书存储区。 */
static _Alignas(16) UCHAR g_tls_metadata[TLS_METADATA_SIZE];
static _Alignas(16) UCHAR g_tls_packet_buf[TLS_PACKET_BUF_SIZE];
static _Alignas(4) UCHAR g_remote_cert_buf[TLS_REMOTE_CERT_BUF_SIZE];
static NX_SECURE_X509_CERT g_remote_cert;
static NX_SECURE_X509_DNS_NAME g_sni_name;

/** @brief NetX MQTT 安全连接回调：配置 P-256 ECC 套件、测试 CA 信任根与 SNI 主机名。 */
static UINT mqtt_tls_setup_cb(NXD_MQTT_CLIENT *client_ptr, NX_SECURE_TLS_SESSION *tls_session,
                              NX_SECURE_X509_CERT *certificate,
                              NX_SECURE_X509_CERT *trusted_certificate)
{
    EXAMPLE_UNUSED(client_ptr);
    EXAMPLE_UNUSED(certificate);

    UINT status = nx_secure_tls_session_create(tls_session, &nx_example_tls_crypto, g_tls_metadata,
                                               sizeof(g_tls_metadata));
    if (status != NX_SUCCESS)
    {
        return status;
    }

    /* 先注册 P-256 椭圆曲线方法，再配置记录缓冲区与证书解析。 */
    status =
        nx_secure_tls_ecc_initialize(tls_session, nx_example_ecc_groups, 1u, nx_example_ecc_curves);
    if (status == NX_SUCCESS)
    {
        status = nx_secure_tls_session_packet_buffer_set(tls_session, g_tls_packet_buf,
                                                         sizeof(g_tls_packet_buf));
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
            trusted_certificate, (UCHAR *)(uintptr_t)nx_example_ca_cert_der,
            (USHORT)sizeof(nx_example_ca_cert_der), NX_NULL, 0u, NX_NULL, 0u,
            NX_SECURE_X509_KEY_TYPE_NONE);
    }
    if (status == NX_SUCCESS)
    {
        status = nx_secure_tls_trusted_certificate_add(tls_session, trusted_certificate);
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

static void app_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);
    char broker_str[20];

    /* 必须在建立 TLS 会话前初始化 NetX Secure 全局子系统。 */
    nx_secure_tls_initialize();

    EXAMPLE_CHECK(nx_packet_pool_create(&g_pool, "mqtts_pool", NX_EX_PAYLOAD_SIZE, g_pool_area,
                                        sizeof(g_pool_area)));
    EXAMPLE_CHECK(nx_ip_create(&g_ip, "mqtts_ip", NX_EX_LOCAL_IP, NX_EX_SUBNET_MASK, &g_pool,
                               nx_example_driver_entry, g_ip_stack, sizeof(g_ip_stack),
                               NX_EX_IP_PRIO));
    EXAMPLE_CHECK(nx_example_configure_dual_pool(&g_ip, &g_pool, &g_ctrl_pool, g_ctrl_pool_area,
                                                 sizeof(g_ctrl_pool_area)));
    EXAMPLE_CHECK(nx_arp_enable(&g_ip, g_arp_cache, sizeof(g_arp_cache)));
    EXAMPLE_CHECK(nx_icmp_enable(&g_ip));
    EXAMPLE_CHECK(nx_tcp_enable(&g_ip));

    (void)nx_example_wait_link_up(&g_ip, example_ms_to_ticks(5000u));

    EXAMPLE_CHECK(nxd_mqtt_client_create(
        &g_mqtt, "wch_mqtts", MQTTS_CLIENT_ID, (UINT)(sizeof(MQTTS_CLIENT_ID) - 1u), &g_ip, &g_pool,
        g_mqtt_stack, sizeof(g_mqtt_stack), NX_EX_WORKER_PRIO, NX_NULL, 0u));

    NXD_ADDRESS broker_ip;
    broker_ip.nxd_ip_version = NX_IP_VERSION_V4;
    broker_ip.nxd_ip_address.v4 = NX_EX_PEER_IP;
    nx_example_format_ipv4(NX_EX_PEER_IP, broker_str, sizeof(broker_str));

    ULONG pub_count = 0u;
    for (;;)
    {
        ULONG link_up = NX_FALSE;
        (void)nx_example_link_poll(&g_ip, &link_up);
        if (link_up == NX_FALSE)
        {
            (void)tx_thread_sleep(example_ms_to_ticks(200u));
            continue;
        }

        EXAMPLE_LOG_INFO(TAG, "MQTTS connecting %s:%u (TLS 1.2 P-256)...", broker_str,
                         NXD_MQTT_TLS_PORT);
        UINT rc = nxd_mqtt_client_secure_connect(&g_mqtt, &broker_ip, NXD_MQTT_TLS_PORT,
                                                 mqtt_tls_setup_cb, 30u, NX_TRUE,
                                                 example_ms_to_ticks(5000u));
        if (rc != NXD_MQTT_SUCCESS)
        {
            EXAMPLE_LOG_WARN(TAG, "secure connect failed (0x%x), retry in 3s", rc);
            example_platform_heartbeat(pub_count);
            for (UINT i = 0u; i < 150u; ++i)
            {
                (void)nx_example_link_poll(&g_ip, NULL);
                (void)tx_thread_sleep(example_ms_to_ticks(20u));
            }
            continue;
        }

        EXAMPLE_LOG_INFO(TAG, "MQTTS TLS handshake succeeded");
        while (rc == NXD_MQTT_SUCCESS)
        {
            (void)nx_example_link_poll(&g_ip, &link_up);
            if (link_up == NX_FALSE)
            {
                break;
            }
            static CHAR msg[] = "{\"encrypted\":true}";
            rc = nxd_mqtt_client_publish(&g_mqtt, MQTTS_TOPIC, (UINT)(sizeof(MQTTS_TOPIC) - 1u),
                                         msg, (UINT)(sizeof(msg) - 1u), NX_FALSE, 1u,
                                         example_ms_to_ticks(2000u));
            if (rc == NXD_MQTT_SUCCESS)
            {
                ++pub_count;
                EXAMPLE_LOG_INFO(TAG, "secure publish #%lu ok", pub_count);
                example_platform_heartbeat(pub_count);
            }
            for (UINT i = 0u; i < 150u; ++i)
            {
                (void)nx_example_link_poll(&g_ip, NULL);
                (void)tx_thread_sleep(example_ms_to_ticks(20u));
            }
        }

        (void)nxd_mqtt_client_disconnect(&g_mqtt);
    }
}

UINT example_init(void)
{
    nx_system_initialize();

    return tx_thread_create(&g_app_thread, "nx_mqtts", app_thread_entry, 0u, g_app_stack,
                            sizeof(g_app_stack), NX_EX_APP_PRIO, NX_EX_APP_PRIO, TX_NO_TIME_SLICE,
                            TX_AUTO_START);
}
