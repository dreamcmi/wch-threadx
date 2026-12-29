<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo MQTT over TLS 加密连接示例说明。 -->

# NetX Duo MQTT over TLS 加密客户端（`NetX/MQTT/TlsClient`）

## 示例功能

演示如何通过 `nxd_mqtt_client_secure_connect()` 与 NetX Secure TLS 1.2（`TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256`）建立加密 MQTT 连接（8883 端口）：在 TLS 回调中装配 P-256 椭圆曲线表、对端证书缓存、测试 CA 信任根与 SNI 扩展，并在握手成功后发送加密 QoS 1 消息。

## 主要 API

- `nx_secure_tls_initialize()`
- `nxd_mqtt_client_secure_connect()`
- `nx_secure_tls_session_create()` / `nx_secure_tls_ecc_initialize()`
- `nx_secure_x509_certificate_initialize()` / `nx_secure_tls_trusted_certificate_add()`
- `nx_secure_tls_remote_certificate_allocate()` / `nx_secure_tls_session_sni_extension_set()`

## 依赖组件

- ThreadX
- NetX Duo + `mqtt` Addon + NetX Secure TLS + NetX Crypto

## 必要配置宏

- `NX_SECURE_ENABLE` / `NX_SECURE_ENABLE_ECC_CIPHERSUITE` / `NX_SECURE_ENABLE_AEAD_CIPHER`（构建系统自动启用）
- `NXD_MQTT_SOCKET_TIMEOUT`

## 硬件要求

- 需 64 KiB 以上 RAM（推荐 CH32H417QEU6 或 CH32V407 等大容量型号）。
- 在主机 `192.168.41.8:8883` 配置使用同测试 CA 签发 P-256 证书的 Mosquitto TLS Broker 即可完成实机加密通信。

## 初始化及运行方法

```powershell
# 双核 CH32H417QEU6（推荐，片上 TRNG 自动参与 TLS 随机数生成）
cmake --preset dual-release -DWCH_EXAMPLE=NetX/MQTT/TlsClient
cmake --build --preset dual-release

# 单核大容量型号（RAM 虚拟驱动示例）
cmake -G Ninja -B build/examples/nx-mqtts-ram --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v407vet6 -DWCH_EXAMPLE=NetX/MQTT/TlsClient -DWCH_NETX_DRIVER=RAM
cmake --build build/examples/nx-mqtts-ram
```

## 预期运行结果

- 握手成功后输出 `MQTTS TLS handshake succeeded` 并周期发布加密遥测消息 `secure publish #N ok`。
- 离线或 Broker 未就绪时安全超时并每 3 秒重试。

## 注意事项

- 本示例使用 [nx_example_certs.h](../../common/nx_example_certs.h) 内嵌的本地测试 CA，**仅限本地开发测试，严禁用于生产环境**。
- 必须先调用 `nx_secure_tls_ecc_initialize()` 再验证或解析 ECDSA 证书。
