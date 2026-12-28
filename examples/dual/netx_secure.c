/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_secure.c
 * @brief H417 的 NetX Secure TLS 1.2 回显服务，使用本机构建提供的 P-256 服务器证书。
 */
#include "netx_service.h"
#include "nx_secure_tls_api.h"
#include "netx_credentials.h"

#if !defined(NX_SECURE_ENABLE_ECC_CIPHERSUITE) || !defined(NX_SECURE_ENABLE_AEAD_CIPHER) ||        \
    defined(NX_SECURE_DISABLE_X509) || defined(NX_SECURE_TLS_SERVER_DISABLED) ||                   \
    !NX_SECURE_TLS_TLS_1_2_ENABLED || NX_SECURE_TLS_TLS_1_0_ENABLED ||                             \
    NX_SECURE_TLS_TLS_1_1_ENABLED || NX_SECURE_TLS_TLS_1_3_ENABLED
#error "This example requires TLS 1.2 with ECC, X.509 and AEAD"
#endif

enum
{
    TLS_PORT = 8443,
    TLS_TIMEOUT = 10 * NX_IP_PERIODIC_RATE,
    TLS_CHUNK = 1024
};

/* 与上游 nx_crypto_generic_ciphersuites.c 的 TLS 1.2 映射一致，仅提供一套 P-256 套件。
   GCM 自带认证标签，不再单独计算记录 MAC。 */
extern NX_CRYPTO_METHOD crypto_method_ecdhe, crypto_method_ecdsa, crypto_method_ec_secp256;
extern NX_CRYPTO_METHOD crypto_method_aes_128_gcm_16, crypto_method_null;
extern NX_CRYPTO_METHOD crypto_method_sha256, crypto_method_tls_prf_sha256;

/* TLS NamedGroup 使用方法编号的低 16 位。 */
static const USHORT groups[] = {(USHORT)NX_CRYPTO_EC_SECP256R1};
static const NX_CRYPTO_METHOD *curves[] = {&crypto_method_ec_secp256};
static NX_SECURE_TLS_CIPHERSUITE_INFO suite = {
    .nx_secure_tls_ciphersuite = TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
    .nx_secure_tls_public_cipher = &crypto_method_ecdhe,
    .nx_secure_tls_public_auth = &crypto_method_ecdsa,
    .nx_secure_tls_session_cipher = &crypto_method_aes_128_gcm_16,
    .nx_secure_tls_iv_size = 16,
    .nx_secure_tls_session_key_size = 16,
    .nx_secure_tls_hash = &crypto_method_null,
    .nx_secure_tls_hash_size = 0,
    .nx_secure_tls_prf = &crypto_method_tls_prf_sha256,
};
static NX_SECURE_X509_CRYPTO x509 = {NX_SECURE_TLS_X509_TYPE_ECDSA_SHA_256, &crypto_method_ecdsa,
                                     &crypto_method_sha256};
static const NX_SECURE_TLS_CRYPTO methods = {
    .nx_secure_tls_ciphersuite_lookup_table = &suite,
    .nx_secure_tls_ciphersuite_lookup_table_size = 1,
    .nx_secure_tls_x509_cipher_table = &x509,
    .nx_secure_tls_x509_cipher_table_size = 1,
    .nx_secure_tls_handshake_hash_sha256_method = &crypto_method_sha256,
    .nx_secure_tls_prf_sha256_method = &crypto_method_tls_prf_sha256,
};

static NX_TCP_SOCKET listener;
static NX_SECURE_TLS_SESSION session;
static NX_SECURE_X509_CERT certificate;
static _Alignas(16) UCHAR metadata[8 * 1024];
static _Alignas(16) UCHAR record_buffer[18 * 1024];
volatile ULONG tls_handshakes, tls_echo_bytes, tls_errors;
volatile UINT tls_last_error;

/** @brief 在服务线程中装配会话。仅成功时由调用者负责删除。
 *  @return NetX Secure 状态码。
 */
static UINT prepare_tls(void)
{
    static UINT initialized;
    if (!initialized)
    {
        nx_secure_tls_initialize();
        initialized = 1;
    }
    ULONG required;
    UINT status = nx_secure_tls_metadata_size_calculate(&methods, &required);
    if (status)
        return status;
    netx_service_log("tls metadata", required);
    if (required > sizeof(metadata))
        return NX_SECURE_TLS_INSUFFICIENT_METADATA_SPACE;
    status = nx_secure_tls_session_create(&session, &methods, metadata, sizeof(metadata));
    if (status)
        return status;

    /* X.509 解析也依赖曲线表，故先登记曲线再解析证书。原始 DER 和各缓冲区常驻。 */
    status = nx_secure_tls_ecc_initialize(&session, groups, 1, curves);
    if (!status)
        status = nx_secure_x509_certificate_initialize(
            &certificate, netx_server_cert, sizeof(netx_server_cert), NX_NULL, 0, netx_server_key,
            sizeof(netx_server_key), NX_SECURE_X509_KEY_TYPE_EC_DER);
    if (!status)
        status = nx_secure_tls_local_certificate_add(&session, &certificate);
    if (!status)
        status =
            nx_secure_tls_session_packet_buffer_set(&session, record_buffer, sizeof(record_buffer));
    if (status)
        nx_secure_tls_session_delete(&session);
    return status;
}

/** @brief 把已解密的包链分块送回。为发送包预留 TLS 头、显式 IV 和认证标签的空间。
 *  @param pool 主包池。
 *  @param input 调用者持有的接收包链，由调用者释放。
 *  @return NetX Duo 或 NetX Secure 状态码。
 */
static UINT echo_record(NX_PACKET_POOL *pool, NX_PACKET *input)
{
    UCHAR block[TLS_CHUNK];
    for (ULONG offset = 0; offset < input->nx_packet_length;)
    {
        ULONG count = input->nx_packet_length - offset;
        if (count > sizeof(block))
            count = sizeof(block);
        ULONG copied;
        UINT status = nx_packet_data_extract_offset(input, offset, block, count, &copied);
        if (status || copied != count)
            return status ? status : NX_INVALID_PACKET;

        NX_PACKET *out;
        status = nx_secure_tls_packet_allocate(&session, pool, &out, TLS_TIMEOUT);
        if (status)
            return status;
        status = nx_packet_data_append(out, block, count, pool, TLS_TIMEOUT);
        if (!status)
            status = nx_secure_tls_session_send(&session, out, TLS_TIMEOUT);
        if (status)
        {
            nx_packet_release(out);
            return status;
        }
        offset += count;
        tls_echo_bytes += count;
    }
    return NX_SUCCESS;
}

/** @brief 处理一条已接受的 TCP 连接，关闭时清空会话队列并保留本地证书。
 *  @param pool 主包池。
 *  @return 协商或收发失败时返回首次错误码，正常关闭返回会话结束状态。
 */
static UINT serve_client(NX_PACKET_POOL *pool)
{
    UINT status = nx_secure_tls_session_start(&session, &listener, TLS_TIMEOUT);
    if (!status)
    {
        ++tls_handshakes;
        netx_service_log("tls handshake", tls_handshakes);
    }
    while (!status && netx_service_link_up())
    {
        NX_PACKET *input = NX_NULL;
        status = nx_secure_tls_session_receive(&session, &input, TLS_TIMEOUT);
        if (status == NX_SECURE_TLS_ALERT_RECEIVED)
        {
            /* 本版 TLS 将 close_notify 和其他告警统一报告，必须检查等级和内容。 */
            UINT level, value;
            if (nx_secure_tls_session_alert_value_get(&session, &level, &value) == NX_SUCCESS &&
                level == NX_SECURE_TLS_ALERT_LEVEL_WARNING &&
                value == NX_SECURE_TLS_ALERT_CLOSE_NOTIFY)
                status = NX_SUCCESS;
            break;
        }
        if (status)
            break;
        if (input == NX_NULL)
            continue;
        status = echo_record(pool, input);
        nx_packet_release(input);
    }
    UINT end = nx_secure_tls_session_end(&session, NX_IP_PERIODIC_RATE);
    return status ? status : end;
}

/** @brief 依次接收连接。失败、超时和正常关闭后均释放 TCP 绑定并重新监听。
 *  @param ip 已启用 TCP 的接口。
 *  @param pool 与接口同寿命的主包池。
 *  @return 链路断开返回成功，监听失败返回 NetX Duo 状态码。
 */
static UINT listen_tls(NX_IP *ip, NX_PACKET_POOL *pool)
{
    UINT status = nx_tcp_server_socket_listen(ip, TLS_PORT, &listener, 1, NX_NULL);
    if (status)
        return status;
    netx_service_log("tls listen", TLS_PORT);
    while (netx_service_link_up())
    {
        if (nx_tcp_server_socket_accept(&listener, TLS_TIMEOUT) == NX_SUCCESS)
        {
            status = serve_client(pool);
            if (status)
            {
                tls_last_error = status;
                ++tls_errors;
                netx_service_log("tls peer", status);
            }
            nx_tcp_socket_disconnect(&listener, NX_IP_PERIODIC_RATE);
        }
        status = nx_tcp_server_socket_unaccept(&listener);
        if (status || !netx_service_link_up())
            break;
        status = nx_tcp_server_socket_relisten(ip, TLS_PORT, &listener);
        if (status == NX_CONNECTION_PENDING)
            status = NX_SUCCESS;
        if (status)
            break;
    }
    nx_tcp_server_socket_unlisten(ip, TLS_PORT);
    return status;
}

/** @brief 在服务线程中运行单连接 TLS 回显，掉线时释放服务对象交由框架重新启动。
 *  @param ip 已启用 TCP 的接口。
 *  @param pool 与接口同寿命的主包池。
 */
void netx_service(NX_IP *ip, NX_PACKET_POOL *pool)
{
    UINT status = prepare_tls();
    if (!status)
    {
        status = nx_tcp_socket_create(ip, &listener, "TLS echo", NX_IP_NORMAL, NX_DONT_FRAGMENT,
                                      NX_IP_TIME_TO_LIVE, 8 * 1460, NX_NULL, NX_NULL);
        if (!status)
        {
            status = listen_tls(ip, pool);
            nx_tcp_socket_delete(&listener);
        }
        nx_secure_tls_session_delete(&session);
    }
    if (status)
    {
        tls_last_error = status;
        ++tls_errors;
        netx_service_log("tls service", status);
    }
}
