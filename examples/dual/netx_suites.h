/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_suites.h
 * @brief 从官方 NetX Secure 表选取 P-256、ECDSA 和 AES-128-GCM 所需方法。
 */
#ifndef WCH_NETX_SUITES_H
#define WCH_NETX_SUITES_H
#include "nx_secure_tls_api.h"

extern NX_CRYPTO_METHOD crypto_method_ecdhe, crypto_method_ecdsa, crypto_method_ec_secp256;
extern NX_CRYPTO_METHOD crypto_method_aes_128_gcm_16, crypto_method_null;
extern NX_CRYPTO_METHOD crypto_method_sha256, crypto_method_tls_prf_sha256;
static const USHORT groups[] = {(USHORT)NX_CRYPTO_EC_SECP256R1};
static const NX_CRYPTO_METHOD *curves[] = {&crypto_method_ec_secp256};
#if NX_SECURE_TLS_TLS_1_3_ENABLED
extern NX_CRYPTO_METHOD crypto_method_hkdf, crypto_method_hmac;
static NX_SECURE_TLS_CIPHERSUITE_INFO suite = {TLS_AES_128_GCM_SHA256,
                                               &crypto_method_ecdhe,
                                               &crypto_method_ecdsa,
                                               &crypto_method_aes_128_gcm_16,
                                               96,
                                               16,
                                               &crypto_method_sha256,
                                               32,
                                               &crypto_method_hkdf};
#else
static NX_SECURE_TLS_CIPHERSUITE_INFO suite = {TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
                                               &crypto_method_ecdhe,
                                               &crypto_method_ecdsa,
                                               &crypto_method_aes_128_gcm_16,
                                               16,
                                               16,
                                               &crypto_method_null,
                                               0,
                                               &crypto_method_tls_prf_sha256};
#endif
static NX_SECURE_X509_CRYPTO x509 = {NX_SECURE_TLS_X509_TYPE_ECDSA_SHA_256, &crypto_method_ecdsa,
                                     &crypto_method_sha256};
static const NX_SECURE_TLS_CRYPTO methods = {
    .nx_secure_tls_ciphersuite_lookup_table = &suite,
    .nx_secure_tls_ciphersuite_lookup_table_size = 1,
    .nx_secure_tls_x509_cipher_table = &x509,
    .nx_secure_tls_x509_cipher_table_size = 1,
    .nx_secure_tls_handshake_hash_sha256_method = &crypto_method_sha256,
    .nx_secure_tls_prf_sha256_method = &crypto_method_tls_prf_sha256,
#if NX_SECURE_TLS_TLS_1_3_ENABLED
    .nx_secure_tls_hkdf_method = &crypto_method_hkdf,
    .nx_secure_tls_hmac_method = &crypto_method_hmac,
    .nx_secure_tls_ecdhe_method = &crypto_method_ecdhe,
#endif
};
#endif
