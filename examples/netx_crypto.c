/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_crypto.c
 * @brief 在一个 ThreadX 线程中用 NetX Crypto 计算摘要、消息认证码和 AES-GCM 回环。
 */
#include "example.h"
#if defined(Core_V3F) || defined(Core_V5F)
#include "platform.h"
#endif
#include "nx_crypto.h"
#include "nx_crypto_sha2.h"
#include "nx_crypto_hmac_sha2.h"
#include "nx_crypto_aes.h"
#include <string.h>

/* 复用上游 nx_crypto_methods.c 定义的软件方法。 */
extern NX_CRYPTO_METHOD crypto_method_sha256;
extern NX_CRYPTO_METHOD crypto_method_hmac_sha256;
extern NX_CRYPTO_METHOD crypto_method_aes_128_gcm_16;

static TX_THREAD worker;
static _Alignas(16) UCHAR worker_stack[3072];

/* 仅由 worker 访问。同步方法返回并清理后，下一次调用才可复用这块内存。 */
static union
{
    NX_CRYPTO_SHA256 sha;
    NX_CRYPTO_SHA256_HMAC hmac;
    NX_CRYPTO_AES aes;
} metadata;

/* 公开样例，密钥和 nonce 只能用于这组固定数据。实际通信须使用独立密钥，
   并确保同一密钥下每次加密使用不同的 nonce。 */
static UCHAR sha_message[] = "abc";
static UCHAR hmac_key[] = "Jefe";
static UCHAR hmac_message[] = "what do ya want for nothing?";
static _Alignas(4) UCHAR aes_key[] = {0xfe, 0xff, 0xe9, 0x92, 0x86, 0x65, 0x73, 0x1c,
                                      0x6d, 0x6a, 0x8f, 0x94, 0x67, 0x30, 0x83, 0x08};
/* NetX Crypto 的 GCM 接口要求在 nonce 之前附加一个长度字节。 */
static UCHAR iv[] = {12, 0xca, 0xfe, 0xba, 0xbe, 0xfa, 0xce, 0xdb, 0xad, 0xde, 0xca, 0xf8, 0x88};
static _Alignas(4) UCHAR aad[] = {0xfe, 0xed, 0xfa, 0xce, 0xde, 0xad, 0xbe, 0xef, 0xfe, 0xed,
                                  0xfa, 0xce, 0xde, 0xad, 0xbe, 0xef, 0xab, 0xad, 0xda, 0xd2};
static _Alignas(4) UCHAR message[] = {
    0xd9, 0x31, 0x32, 0x25, 0xf8, 0x84, 0x06, 0xe5, 0xa5, 0x59, 0x09, 0xc5, 0xaf, 0xf5, 0x26,
    0x9a, 0x86, 0xa7, 0xa9, 0x53, 0x15, 0x34, 0xf7, 0xda, 0x2e, 0x4c, 0x30, 0x3d, 0x8a, 0x31,
    0x8a, 0x72, 0x1c, 0x3c, 0x0c, 0x95, 0x95, 0x68, 0x09, 0x53, 0x2f, 0xcf, 0x0e, 0x24, 0x49,
    0xa6, 0xb5, 0x25, 0xb1, 0x6a, 0xed, 0xf5, 0xaa, 0x0d, 0xe6, 0x57, 0xba, 0x63, 0x7b, 0x39};

/** @brief 调试器在 example_count 为 4 时可查看完整结果。密文末尾为 16 字节认证标签。 */
struct
{
    _Alignas(4) UCHAR sha256[32];
    UCHAR hmac_sha256[32];
    UCHAR ciphertext[sizeof(message) + 16];
    UCHAR plaintext[sizeof(message)];
} crypto_result;
volatile ULONG example_count;

/** @brief 同步执行一次软件方法。初始化成功后，无论操作成功与否都清理上下文。
 *  @param method 本例使用的 SHA-256、HMAC-SHA-256 或 AES-128-GCM 方法。
 *  @param op 摘要或认证、加密、解密。
 *  @param key 密钥，计算普通摘要时为空。
 *  @param key_bits 密钥长度，单位为位。
 *  @param input 输入数据，GCM 解密时包括认证标签。
 *  @param length 输入字节数。
 *  @param output 调用方提供的输出区，仅成功返回后可用。
 *  @param capacity 输出区字节数。
 *  @return NetX Crypto 状态码。
 */
static UINT run_method(NX_CRYPTO_METHOD *method, UINT op, UCHAR *key, NX_CRYPTO_KEY_SIZE key_bits,
                       UCHAR *input, ULONG length, UCHAR *output, ULONG capacity)
{
    VOID *handle = NX_CRYPTO_NULL;
    UINT status =
        method->nx_crypto_init(method, key, key_bits, &handle, &metadata, sizeof(metadata));
    if (status != NX_CRYPTO_SUCCESS)
        return status;

    UCHAR *nonce = NX_CRYPTO_NULL;
    if (method == &crypto_method_aes_128_gcm_16)
    {
        /* AAD 仅参与认证，缓冲区必须保留到紧接着的加密或解密完成。 */
        nonce = iv;
        status = method->nx_crypto_operation(NX_CRYPTO_SET_ADDITIONAL_DATA, handle, method, key,
                                             key_bits, aad, sizeof(aad), NX_CRYPTO_NULL,
                                             NX_CRYPTO_NULL, 0, &metadata, sizeof(metadata),
                                             NX_CRYPTO_NULL, NX_CRYPTO_NULL);
    }
    if (status == NX_CRYPTO_SUCCESS)
        status = method->nx_crypto_operation(op, handle, method, key, key_bits, input, length,
                                             nonce, output, capacity, &metadata, sizeof(metadata),
                                             NX_CRYPTO_NULL, NX_CRYPTO_NULL);
    UINT cleanup = method->nx_crypto_cleanup(&metadata);
    return status == NX_CRYPTO_SUCCESS ? cleanup : status;
}

/** @brief 上电仅运行一遍固定样例。成功完成每一步后发布进度。
 *  @param input 未使用。
 */
static void worker_entry(ULONG input)
{
    (void)input;
    example_check(nx_crypto_initialize());
#ifdef WCH_NETX_RANDOM
    /* 演示从独立 Crypto 的硬件随机源取一个字，不记录，也不改变下方公开样例的输入。 */
    (void)NX_CRYPTO_RAND();
#endif
    example_check(run_method(&crypto_method_sha256, NX_CRYPTO_AUTHENTICATE, NX_CRYPTO_NULL, 0,
                             sha_message, sizeof(sha_message) - 1u, crypto_result.sha256,
                             sizeof(crypto_result.sha256)));
    example_count = 1;
    example_check(run_method(&crypto_method_hmac_sha256, NX_CRYPTO_AUTHENTICATE, hmac_key,
                             (sizeof(hmac_key) - 1u) * 8u, hmac_message, sizeof(hmac_message) - 1u,
                             crypto_result.hmac_sha256, sizeof(crypto_result.hmac_sha256)));
    example_count = 2;
    example_check(run_method(&crypto_method_aes_128_gcm_16, NX_CRYPTO_ENCRYPT, aes_key,
                             sizeof(aes_key) * 8u, message, sizeof(message),
                             crypto_result.ciphertext, sizeof(crypto_result.ciphertext)));
    example_count = 3;

    /* GCM 可能在核对标签前写出明文，先写到线程私有的临时区，认证成功后才发布。 */
    _Alignas(4) UCHAR clear[sizeof(message)];
    UINT status = run_method(&crypto_method_aes_128_gcm_16, NX_CRYPTO_DECRYPT, aes_key,
                             sizeof(aes_key) * 8u, crypto_result.ciphertext,
                             sizeof(crypto_result.ciphertext), clear, sizeof(clear));
    if (status == NX_CRYPTO_SUCCESS)
        memcpy(crypto_result.plaintext, clear, sizeof(clear));
    NX_CRYPTO_MEMSET(clear, 0, sizeof(clear));
    example_check(status);
    example_count = 4;
#if defined(Core_V3F) || defined(Core_V5F)
    wch_log("crypto", example_count);
#endif
#ifdef WCH_AMP
    for (;;)
    {
        (void)amp_poll();
        example_check(tx_thread_sleep(TX_TIMER_TICKS_PER_SECOND / 100u));
    }
#endif
}

/** @brief 初始化栈检查并创建工作线程，无需网卡或 IP 实例。
 *  @param first_unused_memory 内核空闲区首地址。本例使用静态内存。
 */
void tx_application_define(void *first_unused_memory)
{
    (void)first_unused_memory;
    example_init();
    example_check(tx_thread_create(&worker, "crypto", worker_entry, 0, worker_stack,
                                   sizeof(worker_stack), 5, 5, TX_NO_TIME_SLICE, TX_AUTO_START));
}
