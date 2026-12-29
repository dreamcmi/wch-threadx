<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Secure X.509 证书加载与校验回调示例说明。 -->

# NetX Secure X.509 证书校验（`NetX/TLS/CertificateVerify`）

## 示例功能

演示 NetX Secure X.509 证书解析、信任库管理与自定义验证回调：启动后先离线解析测试 CA 与叶证书，断言验证正确/错误 DNS 主机名（CN/SAN）、`KeyUsage` 与 `ExtendedKeyUsage (serverAuth)` 扩展；随后注册根 CA 信任锚与 `nx_secure_tls_session_certificate_callback_set()` 回调，周期连接对端 TLS 8443 服务进行实机证书链校验。

## 主要 API

- `nx_secure_x509_certificate_initialize()`
- `nx_secure_x509_common_name_dns_check()`
- `nx_secure_x509_key_usage_extension_parse()` / `nx_secure_x509_extended_key_usage_extension_parse()`
- `nx_secure_tls_trusted_certificate_add()` / `nx_secure_tls_remote_certificate_allocate()`
- `nx_secure_tls_session_certificate_callback_set()` / `nx_secure_tls_session_time_function_set()`

## 依赖组件

- ThreadX
- NetX Duo + NetX Secure TLS + NetX Crypto

## 必要配置宏

- `NX_SECURE_ENABLE` / `NX_SECURE_ENABLE_ECC_CIPHERSUITE` / `NX_SECURE_ENABLE_AEAD_CIPHER`

## 硬件要求

- 需 64 KiB 以上 RAM（推荐 CH32H417QEU6 或 CH32V407）。
- 即使无外部服务端（含 RAM 驱动模式），启动阶段也会完整执行本地 X.509 证书解析与正反例主机名/用途校验。

## 初始化及运行方法

```powershell
cmake --preset dual-release -DWCH_EXAMPLE=NetX/TLS/CertificateVerify
cmake --build --preset dual-release

cmake -G Ninja -B build/examples/nx-tls-cert-ram --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v407vet6 -DWCH_EXAMPLE=NetX/TLS/CertificateVerify -DWCH_NETX_DRIVER=RAM
cmake --build build/examples/nx-tls-cert-ram
```

## 预期运行结果

- 启动即输出 `local X.509 self-test PASSED`。
- 对端运行 `NetX/TLS/SessionManagement` 或同 CA 签发证书的 TLS 服务端时，握手触发 `cert_verify_callback` 并打印 `peer certificate DNS + EKU verification PASSED`。

## 注意事项

- NetX Secure 默认只验证签名链与有效期（若设置了时间回调），主机名（CN/SAN）匹配与 EKU 限制应通过 `nx_secure_tls_session_certificate_callback_set()` 在应用层显式强制检查。
- [nx_example_certs.h](../../common/nx_example_certs.h) 仅限本地开发测试，严禁用于生产环境。
