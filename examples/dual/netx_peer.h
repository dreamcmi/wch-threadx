/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_peer.h
 * @brief 直连客户端绑定构建时选定的对端证书，一次只使用一个会话。
 */
#ifndef WCH_NETX_PEER_H
#define WCH_NETX_PEER_H
#include "netx_suites.h"
#include "netx_trust.h"
#include <string.h>

static NXD_ADDRESS peer = {.nxd_ip_version = NX_IP_VERSION_V4,
                           .nxd_ip_address.v4 = IP_ADDRESS(192, 168, 41, 8)};
static _Alignas(16) UCHAR metadata[16 * 1024], record_buffer[18 * 1024];
static NX_SECURE_X509_CERT anchor;
static volatile ULONG peer_checks;

/** @brief 演示时以构建时刻为起点。实际产品应替换成可信 UTC 时钟。 */
static ULONG example_time(void)
{
    return NETX_BUILD_UTC + tx_time_get() / TX_TIMER_TICKS_PER_SECOND;
}

/** @brief 在 NetX 内置校验之外逐字节核对对端叶证书。 */
static ULONG check_peer(NX_SECURE_TLS_SESSION *session, NX_SECURE_X509_CERT *cert)
{
    (void)session;
    if (!cert || cert->nx_secure_x509_certificate_raw_data_length != sizeof(netx_peer_cert) ||
        memcmp(cert->nx_secure_x509_certificate_raw_data, netx_peer_cert, sizeof(netx_peer_cert)))
        return NX_NOT_SUCCESSFUL;
    ++peer_checks;
    return NX_SUCCESS;
}

/** @brief 仅向当前会话添加直连对端的公有证书。 */
static UINT trust_peer(NX_SECURE_TLS_SESSION *s)
{
    UINT status = nx_secure_tls_ecc_initialize(s, groups, 1, curves);
    if (!status)
        status = nx_secure_x509_certificate_initialize(&anchor, netx_peer_ca, sizeof(netx_peer_ca),
                                                       NX_NULL, 0, NX_NULL, 0,
                                                       NX_SECURE_X509_KEY_TYPE_NONE);
    if (!status)
        status = nx_secure_tls_trusted_certificate_add(s, &anchor);
    if (!status)
        status = nx_secure_tls_session_time_function_set(s, example_time);
    if (!status)
        status = nx_secure_tls_session_certificate_callback_set(s, check_peer);
    return status;
}
#endif
