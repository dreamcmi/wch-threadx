<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 独立 NetX Crypto 加密库示例说明。 -->

# 独立 NetX Crypto（`NetX/Crypto/Standalone`）

## 示例功能

演示在**不引入网卡、不启动 IP 协议栈**的纯算法模式（`NX_CRYPTO_STANDALONE_ENABLE`，兼容短别名 `-DWCH_EXAMPLE=netx_crypto`）下直接使用 NetX Crypto 计算并校验：

1. **SHA-256** 流式摘要（FIPS 180-4 `"abc"` 标准向量）
2. **HMAC-SHA-256** 消息认证码（RFC 4231 Case 2 标准向量）
3. **AES-128-GCM** 认证加密、认证解密及标签 1 比特篡改拒收检测（NIST SP 800-38D Case 4 标准向量）

## 主要 API

- `nx_crypto_initialize()`
- `crypto_method_sha256`（`nx_crypto_init` / `nx_crypto_operation` / `nx_crypto_cleanup`）
- `crypto_method_hmac_sha256`
- `crypto_method_aes_128_gcm_16`（`NX_CRYPTO_SET_ADDITIONAL_DATA` / `NX_CRYPTO_ENCRYPT` / `NX_CRYPTO_DECRYPT`）

## 依赖组件

- ThreadX
- NetX Crypto（独立库，无 IP 栈依赖）

## 必要配置宏

- `NX_CRYPTO_STANDALONE_ENABLE`（构建系统为本示例自动定义）
- `NX_SECURE_KEY_CLEAR`（`cleanup` 时自动清零密钥与上下文内存）

## 硬件要求

无需以太网外设，支持 ≥16 KiB RAM 与 ≥64 KiB Flash 的任意单核及双核目标。

## 初始化及运行方法

```powershell
# 单核预设（映射至本示例）
cmake --preset single-netx-crypto-v317
cmake --build --preset single-netx-crypto-v317

# 双核预设
cmake --preset dual-netx-crypto
cmake --build --preset dual-netx-crypto

# 任意 ≥16 KiB RAM 单核目标
cmake -G Ninja -B build/examples/nx-crypto --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=NetX/Crypto/Standalone
cmake --build build/examples/nx-crypto
```

## 预期运行结果

- 依次输出：
  - `SHA-256 vector PASSED`
  - `HMAC-SHA-256 vector PASSED`
  - `AES-128-GCM encrypt/decrypt/tamper-check PASSED`
  - `all standalone NetX Crypto self-tests PASSED`
- 随后每 1 秒递增 `example_count`。

## 注意事项

- NetX Crypto 的 AES-GCM 接口约定 `iv_ptr[0]` 为 Nonce 长度字节（如 12 字节 Nonce 须传 13 字节数组 `{12, ...}`）。
- 实际产品通信中切勿复用同一密钥和相同 Nonce，且每次加密完成后应调用 `nx_crypto_cleanup()` 擦除密钥调度上下文。
