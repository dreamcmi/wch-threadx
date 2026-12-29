/**
 * SPDX-License-Identifier: Apache-2.0
 * @file example.c
 * @brief 独立 NetX Crypto 示例（无需网卡与 IP 栈）：验证 SHA-256、HMAC-SHA-256 与 AES-128-GCM
 * 标准向量及篡改检测。
 */
#include "nx_example_common.h"
#include "nx_crypto.h"
#include "nx_crypto_sha2.h"
#include "nx_crypto_hmac_sha2.h"
#include "nx_crypto_aes.h"

#define TAG "NX_CRYPTO"

#if defined(WCH_RAM_KB) && (WCH_RAM_KB <= 32)
#define CRYPTO_STACK_SIZE 2048u
#else
#define CRYPTO_STACK_SIZE 3072u
#endif

/* 复用上游 NetX Crypto 库提供的标准软件加密方法结构。 */
extern NX_CRYPTO_METHOD crypto_method_sha256;
extern NX_CRYPTO_METHOD crypto_method_hmac_sha256;
extern NX_CRYPTO_METHOD crypto_method_aes_128_gcm_16;

static TX_THREAD g_worker_thread;
static EXAMPLE_STACK_ALIGN UCHAR g_worker_stack[CRYPTO_STACK_SIZE];

/* 仅由单个工作线程串行使用，每次操作完成后通过 cleanup 清零敏感上下文。 */
static _Alignas(4) union
{
    NX_CRYPTO_SHA256 sha256;
    NX_CRYPTO_SHA256_HMAC hmac_sha256;
    NX_CRYPTO_AES aes;
} g_crypto_meta;

/* 公开标准测试向量（FIPS 180-4 / RFC 4231 / NIST SP 800-38D Case 4），仅用于算法自检。 */
static UCHAR g_sha_msg[] = "abc";
static const UCHAR g_sha_expected[32] = {
    0xBAu, 0x78u, 0x16u, 0xBFu, 0x8Fu, 0x01u, 0xCFu, 0xEAu, 0x41u, 0x41u, 0x40u,
    0xDEu, 0x5Du, 0xAEu, 0x22u, 0x23u, 0xB0u, 0x03u, 0x61u, 0xA3u, 0x96u, 0x17u,
    0x7Au, 0x9Cu, 0xB4u, 0x10u, 0xFFu, 0x61u, 0xF2u, 0x00u, 0x15u, 0xADu,
};

static UCHAR g_hmac_key[] = "Jefe";
static UCHAR g_hmac_msg[] = "what do ya want for nothing?";
static const UCHAR g_hmac_expected[32] = {
    0x5Bu, 0xDCu, 0xC1u, 0x46u, 0xBFu, 0x60u, 0x75u, 0x4Eu, 0x6Au, 0x04u, 0x24u,
    0x26u, 0x08u, 0x95u, 0x75u, 0xC7u, 0x5Au, 0x00u, 0x3Fu, 0x08u, 0x9Du, 0x27u,
    0x39u, 0x83u, 0x9Du, 0xECu, 0x58u, 0xB9u, 0x64u, 0xECu, 0x38u, 0x43u,
};

static _Alignas(4) UCHAR g_aes_key[16] = {
    0xFEu, 0xFFu, 0xE9u, 0x92u, 0x86u, 0x65u, 0x73u, 0x1Cu,
    0x6Du, 0x6Au, 0x8Fu, 0x94u, 0x67u, 0x30u, 0x83u, 0x08u,
};

/* NetX Crypto AES-GCM 要求 IV 首字节存放 Nonce 字节长度（12），其后紧跟 12 字节 Nonce。 */
static UCHAR g_aes_iv[13] = {
    12u, 0xCAu, 0xFEu, 0xBAu, 0xBEu, 0xFAu, 0xCEu, 0xDBu, 0xADu, 0xDEu, 0xCAu, 0xF8u, 0x88u,
};

static _Alignas(4) UCHAR g_aes_aad[20] = {
    0xFEu, 0xEDu, 0xFAu, 0xCEu, 0xDEu, 0xADu, 0xBEu, 0xEFu, 0xFEu, 0xEDu,
    0xFAu, 0xCEu, 0xDEu, 0xADu, 0xBEu, 0xEFu, 0xABu, 0xADu, 0xDAu, 0xD2u,
};

static _Alignas(4) UCHAR g_aes_plain[60] = {
    0xD9u, 0x31u, 0x32u, 0x25u, 0xF8u, 0x84u, 0x06u, 0xE5u, 0xA5u, 0x59u, 0x09u, 0xC5u,
    0xAFu, 0xF5u, 0x26u, 0x9Au, 0x86u, 0xA7u, 0xA9u, 0x53u, 0x15u, 0x34u, 0xF7u, 0xDAu,
    0x2Eu, 0x4Cu, 0x30u, 0x3Du, 0x8Au, 0x31u, 0x8Au, 0x72u, 0x1Cu, 0x3Cu, 0x0Cu, 0x95u,
    0x95u, 0x68u, 0x09u, 0x53u, 0x2Fu, 0xCFu, 0x0Eu, 0x24u, 0x49u, 0xA6u, 0xB5u, 0x25u,
    0xB1u, 0x6Au, 0xEDu, 0xF5u, 0xAAu, 0x0Du, 0xE6u, 0x57u, 0xBAu, 0x63u, 0x7Bu, 0x39u,
};

static const UCHAR g_aes_ct_expected[60] = {
    0x42u, 0x83u, 0x1Eu, 0xC2u, 0x21u, 0x77u, 0x74u, 0x24u, 0x4Bu, 0x72u, 0x21u, 0xB7u,
    0x84u, 0xD0u, 0xD4u, 0x9Cu, 0xE3u, 0xAAu, 0x21u, 0x2Fu, 0x2Cu, 0x02u, 0xA4u, 0xE0u,
    0x35u, 0xC1u, 0x7Eu, 0x23u, 0x29u, 0xACu, 0xA1u, 0x2Eu, 0x21u, 0xD5u, 0x14u, 0xB2u,
    0x54u, 0x66u, 0x93u, 0x1Cu, 0x7Du, 0x8Fu, 0x6Au, 0x5Au, 0xACu, 0x84u, 0xAAu, 0x05u,
    0x1Bu, 0xA3u, 0x0Bu, 0x39u, 0x6Au, 0x0Au, 0xACu, 0x97u, 0x3Du, 0x58u, 0xE0u, 0x91u,
};

static const UCHAR g_aes_tag_expected[16] = {
    0x5Bu, 0xC9u, 0x4Fu, 0xBCu, 0x32u, 0x21u, 0xA5u, 0xDBu,
    0x94u, 0xFAu, 0xE9u, 0x5Au, 0xE7u, 0x12u, 0x1Au, 0x47u,
};

static _Alignas(4) UCHAR g_digest[32];
static _Alignas(4) UCHAR g_hmac[32];
static _Alignas(4) UCHAR g_ciphertext_tag[sizeof(g_aes_plain) + 16u];
static _Alignas(4) UCHAR g_decrypted[sizeof(g_aes_plain)];

/** @brief 演示 SHA-256 流式计算并与 FIPS 180-4 向量逐字节比对。 */
static void test_sha256(void)
{
    VOID *handler = NX_CRYPTO_NULL;
    NX_CRYPTO_METHOD *m = &crypto_method_sha256;

    EXAMPLE_CHECK(m->nx_crypto_init(m, NX_CRYPTO_NULL, 0u, &handler, &g_crypto_meta.sha256,
                                    sizeof(g_crypto_meta.sha256)));
    EXAMPLE_CHECK(m->nx_crypto_operation(NX_CRYPTO_HASH_INITIALIZE, handler, m, NX_CRYPTO_NULL, 0u,
                                         NX_CRYPTO_NULL, 0u, NX_CRYPTO_NULL, NX_CRYPTO_NULL, 0u,
                                         &g_crypto_meta.sha256, sizeof(g_crypto_meta.sha256),
                                         NX_CRYPTO_NULL, NX_CRYPTO_NULL));
    EXAMPLE_CHECK(m->nx_crypto_operation(
        NX_CRYPTO_HASH_UPDATE, handler, m, NX_CRYPTO_NULL, 0u, g_sha_msg,
        (ULONG)(sizeof(g_sha_msg) - 1u), NX_CRYPTO_NULL, NX_CRYPTO_NULL, 0u, &g_crypto_meta.sha256,
        sizeof(g_crypto_meta.sha256), NX_CRYPTO_NULL, NX_CRYPTO_NULL));
    EXAMPLE_CHECK(m->nx_crypto_operation(
        NX_CRYPTO_HASH_CALCULATE, handler, m, NX_CRYPTO_NULL, 0u, NX_CRYPTO_NULL, 0u,
        NX_CRYPTO_NULL, g_digest, sizeof(g_digest), &g_crypto_meta.sha256,
        sizeof(g_crypto_meta.sha256), NX_CRYPTO_NULL, NX_CRYPTO_NULL));
    EXAMPLE_CHECK(m->nx_crypto_cleanup(&g_crypto_meta.sha256));

    EXAMPLE_ASSERT(memcmp(g_digest, g_sha_expected, sizeof(g_sha_expected)) == 0);
    EXAMPLE_LOG_INFO(TAG, "SHA-256 vector PASSED");
}

/** @brief 演示 HMAC-SHA-256 消息认证码计算并与 RFC 4231 Case 2 向量比对。 */
static void test_hmac_sha256(void)
{
    VOID *handler = NX_CRYPTO_NULL;
    NX_CRYPTO_METHOD *m = &crypto_method_hmac_sha256;
    const NX_CRYPTO_KEY_SIZE key_bits = (NX_CRYPTO_KEY_SIZE)((sizeof(g_hmac_key) - 1u) * 8u);

    EXAMPLE_CHECK(m->nx_crypto_init(m, g_hmac_key, key_bits, &handler, &g_crypto_meta.hmac_sha256,
                                    sizeof(g_crypto_meta.hmac_sha256)));
    EXAMPLE_CHECK(
        m->nx_crypto_operation(NX_CRYPTO_AUTHENTICATE, handler, m, g_hmac_key, key_bits, g_hmac_msg,
                               (ULONG)(sizeof(g_hmac_msg) - 1u), NX_CRYPTO_NULL, g_hmac,
                               sizeof(g_hmac), &g_crypto_meta.hmac_sha256,
                               sizeof(g_crypto_meta.hmac_sha256), NX_CRYPTO_NULL, NX_CRYPTO_NULL));
    EXAMPLE_CHECK(m->nx_crypto_cleanup(&g_crypto_meta.hmac_sha256));

    EXAMPLE_ASSERT(memcmp(g_hmac, g_hmac_expected, sizeof(g_hmac_expected)) == 0);
    EXAMPLE_LOG_INFO(TAG, "HMAC-SHA-256 vector PASSED");
}

/** @brief 演示 AES-128-GCM 认证加密、认证解密还原以及 1 比特篡改拒收检测。 */
static void test_aes_128_gcm(void)
{
    VOID *handler = NX_CRYPTO_NULL;
    NX_CRYPTO_METHOD *m = &crypto_method_aes_128_gcm_16;

    EXAMPLE_CHECK(m->nx_crypto_init(m, g_aes_key, NX_CRYPTO_AES_128_KEY_LEN_IN_BITS, &handler,
                                    &g_crypto_meta.aes, sizeof(g_crypto_meta.aes)));

    /* 1. 绑定附加认证数据（AAD），随后执行认证加密生成 [密文(60B) || Tag(16B)]。 */
    EXAMPLE_CHECK(m->nx_crypto_operation(
        NX_CRYPTO_SET_ADDITIONAL_DATA, handler, m, NX_CRYPTO_NULL, 0u, g_aes_aad, sizeof(g_aes_aad),
        NX_CRYPTO_NULL, NX_CRYPTO_NULL, 0u, &g_crypto_meta.aes, sizeof(g_crypto_meta.aes),
        NX_CRYPTO_NULL, NX_CRYPTO_NULL));
    EXAMPLE_CHECK(m->nx_crypto_operation(
        NX_CRYPTO_ENCRYPT, handler, m, NX_CRYPTO_NULL, 0u, g_aes_plain, sizeof(g_aes_plain),
        g_aes_iv, g_ciphertext_tag, sizeof(g_ciphertext_tag), &g_crypto_meta.aes,
        sizeof(g_crypto_meta.aes), NX_CRYPTO_NULL, NX_CRYPTO_NULL));

    EXAMPLE_ASSERT(memcmp(g_ciphertext_tag, g_aes_ct_expected, sizeof(g_aes_ct_expected)) == 0);
    EXAMPLE_ASSERT(memcmp(g_ciphertext_tag + sizeof(g_aes_plain), g_aes_tag_expected,
                          sizeof(g_aes_tag_expected)) == 0);

    /* 2. 使用同一密钥、IV 与 AAD 执行认证解密，核对明文完全还原。 */
    memset(g_decrypted, 0, sizeof(g_decrypted));
    EXAMPLE_CHECK(m->nx_crypto_operation(
        NX_CRYPTO_DECRYPT, handler, m, NX_CRYPTO_NULL, 0u, g_ciphertext_tag,
        sizeof(g_ciphertext_tag), g_aes_iv, g_decrypted, sizeof(g_decrypted), &g_crypto_meta.aes,
        sizeof(g_crypto_meta.aes), NX_CRYPTO_NULL, NX_CRYPTO_NULL));
    EXAMPLE_ASSERT(memcmp(g_decrypted, g_aes_plain, sizeof(g_aes_plain)) == 0);

    /* 3. 反例测试：翻转认证标签 1 比特，验证认证解密必须返回 NX_CRYPTO_AUTHENTICATION_FAILED。 */
    g_ciphertext_tag[sizeof(g_ciphertext_tag) - 1u] ^= 0x01u;
    UINT tamper_rc = m->nx_crypto_operation(
        NX_CRYPTO_DECRYPT, handler, m, NX_CRYPTO_NULL, 0u, g_ciphertext_tag,
        sizeof(g_ciphertext_tag), g_aes_iv, g_decrypted, sizeof(g_decrypted), &g_crypto_meta.aes,
        sizeof(g_crypto_meta.aes), NX_CRYPTO_NULL, NX_CRYPTO_NULL);
    EXAMPLE_CHECK_STATUS(tamper_rc, NX_CRYPTO_AUTHENTICATION_FAILED);

    EXAMPLE_CHECK(m->nx_crypto_cleanup(&g_crypto_meta.aes));
    EXAMPLE_LOG_INFO(TAG, "AES-128-GCM encrypt/decrypt/tamper-check PASSED");
}

static void worker_thread_entry(ULONG thread_input)
{
    EXAMPLE_UNUSED(thread_input);

    /* 独立模式调用 nx_crypto_initialize()，无需调用 nx_system_initialize() 或创建 IP 实例。 */
    EXAMPLE_CHECK(nx_crypto_initialize());

    test_sha256();
    example_platform_heartbeat(1u);

    test_hmac_sha256();
    example_platform_heartbeat(2u);

    test_aes_128_gcm();
    example_platform_heartbeat(3u);

    EXAMPLE_LOG_INFO(TAG, "all standalone NetX Crypto self-tests PASSED");

    ULONG cycle = 3u;
    for (;;)
    {
        ++cycle;
        example_platform_heartbeat(cycle);
        (void)tx_thread_sleep(example_ms_to_ticks(1000u));
    }
}

UINT example_init(void)
{
    return tx_thread_create(&g_worker_thread, "nx_crypto", worker_thread_entry, 0u, g_worker_stack,
                            sizeof(g_worker_stack), 6u, 6u, TX_NO_TIME_SLICE, TX_AUTO_START);
}
