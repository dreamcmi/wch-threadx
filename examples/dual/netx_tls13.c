/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_tls13.c
 * @brief H417 TLS 1.3 客户端。
 */
#include "netx_service.h"
#include "netx_peer.h"
#include "netx_requests.h"

static volatile struct
{
    ULONG rounds, https, mqtts, bytes, checksum, checks, setup;
} secure_status;

/** @brief 官方 Web 和 MQTT 客户端在建立 TCP 后调用，唯一套件限定为 TLS 1.3。 */
static UINT client_security(NX_SECURE_TLS_SESSION *s)
{
    static NX_SECURE_X509_CERT remote;
    static _Alignas(16) UCHAR cert_bytes[2048];
    UINT status = nx_secure_tls_session_create(s, &methods, metadata, sizeof(metadata));
    if (!status)
        status = trust_peer(s);
    if (!status)
        status = nx_secure_tls_session_packet_buffer_set(s, record_buffer, sizeof(record_buffer));
    if (!status)
        status =
            nx_secure_tls_remote_certificate_allocate(s, &remote, cert_bytes, sizeof(cert_bytes));
    if (!status)
        status = nx_secure_tls_session_protocol_version_override(s, NX_SECURE_TLS_VERSION_TLS_1_3);
    secure_status.setup = status;
    return status;
}

/** @brief 顺序运行 HTTPS 下载和 MQTTS 发布订阅，两个客户端各自创建和删除会话。 */
void netx_service(NX_IP *ip, NX_PACKET_POOL *pool)
{
    static UINT initialized;
    if (!initialized)
    {
        nx_secure_tls_initialize();
        initialized = 1;
    }
    secure_status.https = read_web(ip, pool, &peer, "h563.local");
    secure_status.bytes = web_bytes;
    secure_status.checksum = web_checksum;
    netx_service_log("https", secure_status.https);
    secure_status.mqtts = exchange_mqtt(ip, pool, &peer);
    netx_service_log("mqtts", secure_status.mqtts);
    secure_status.checks = peer_checks;
    ++secure_status.rounds;
    tx_thread_sleep(4 * NX_IP_PERIODIC_RATE);
}
