/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_random.h
 * @brief 将 NetX Duo、NetX Secure 和 NetX Crypto 的随机数请求绑定到 CH32H417 RNG。
 */
#ifndef WCH_H417_NETX_RANDOM_H
#define WCH_H417_NETX_RANDOM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** @brief V3F 完成系统时钟初始化后、唤醒 V5F 前调用一次，确认 RNG 就绪。 */
    void wch_netx_random_init(void);

    /** @brief 在运行 Crypto 或网络栈的核上轮询 RNG，不挂起线程，超时或硬件报错时停机。
     *  @return 直接从硬件取得的 32 位无符号数。
     */
    uint32_t wch_netx_random(void);

#ifdef __cplusplus
}
#endif

/* 两套接口均应在上游设置缺省值前绑定。硬件自行产生种子，不接受软件播种。 */
#if defined(NX_RAND) || defined(NX_SRAND) || defined(NX_CRYPTO_RAND) || defined(NX_CRYPTO_SRAND)
#error "Conflicting NetX random source for CH32H417"
#endif
#define NX_RAND wch_netx_random
#define NX_SRAND(seed) ((void)(seed))
#define NX_CRYPTO_RAND NX_RAND
#define NX_CRYPTO_SRAND NX_SRAND

#endif
