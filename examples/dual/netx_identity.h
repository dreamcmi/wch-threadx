/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_identity.h
 * @brief 给一个已创建的 TLS 或 DTLS 会话配置 H417 的测试身份。
 */
#ifndef WCH_NETX_IDENTITY_H
#define WCH_NETX_IDENTITY_H
#include "netx_suites.h"
#include "netx_credentials.h"
static _Alignas(16) UCHAR metadata[16 * 1024], record_buffer[18 * 1024];
static NX_SECURE_X509_CERT local_certificate;

/** @brief 官方证书解析器需要先登记曲线。DER 和身份对象在会话期间常驻。 */
static UINT load_identity(NX_SECURE_TLS_SESSION *tls)
{
    UINT rc = nx_secure_tls_ecc_initialize(tls, groups, 1, curves);
    if (!rc)
        rc = nx_secure_x509_certificate_initialize(
            &local_certificate, netx_server_cert, sizeof(netx_server_cert), NX_NULL, 0,
            netx_server_key, sizeof(netx_server_key), NX_SECURE_X509_KEY_TYPE_EC_DER);
    return rc;
}
#endif
