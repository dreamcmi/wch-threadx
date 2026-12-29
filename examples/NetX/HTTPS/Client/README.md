<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo HTTPS Client 示例说明。 -->

# NetX Duo HTTPS Client（`NetX/HTTPS/Client`）

## 示例功能

演示使用 `nx_web_http_client_get_secure_start()` 结合 NetX Secure TLS 1.2（P-256 ECDSA + AES-128-GCM）向 HTTPS 服务端（默认 `192.168.41.8:443`）发起加密 GET 请求，验证对端 X.509 证书链与有效期并流式读取响应正文。

## 主要 API

- `nx_secure_tls_initialize()`
- `nx_web_http_client_get_secure_start()`
- `nx_web_http_client_response_body_get()`
- `nx_secure_tls_session_create()` / `nx_secure_tls_ecc_initialize()`
- `nx_secure_x509_certificate_initialize()` / `nx_secure_tls_trusted_certificate_add()`

## 依赖组件

- ThreadX
- NetX Duo + `web_client` Addon + NetX Secure TLS + NetX Crypto

## 必要配置宏

- `NX_WEB_HTTPS_ENABLE` / `NX_SECURE_ENABLE` / `NX_SECURE_ENABLE_ECC_CIPHERSUITE` / `NX_SECURE_ENABLE_AEAD_CIPHER`（构建系统自动启用）

## 硬件要求

- 需 64 KiB 以上 RAM（推荐 CH32H417QEU6 或 CH32V407 等大容量目标）。
- 可对接运行 `NetX/HTTPS/Server` 的另一块板，或在主机 `192.168.41.8:443` 使用同一测试 CA 签发的服务端证书启动 HTTPS 服务。

## 初始化及运行方法

```powershell
cmake --preset dual-release -DWCH_EXAMPLE=NetX/HTTPS/Client -DWCH_NETX_DRIVER=ETH
cmake --build --preset dual-release

cmake -G Ninja -B build/examples/nx-https-cli-ram --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v407vet6 -DWCH_EXAMPLE=NetX/HTTPS/Client -DWCH_NETX_DRIVER=RAM
cmake --build build/examples/nx-https-cli-ram
```

## 预期运行结果

- 仅在 NetX 接受 HTTP 状态、读至 `NX_WEB_HTTP_GET_DONE` 且正文非空时打印 `HTTPS response received (<N> B)`。普通响应核对声明的非零 `Content-Length`，分块响应由 NetX 解析结束标记。正文可为任意内容。
- 空正文单独打印 `HTTPS empty response`。服务端中途断开、响应状态错误或单次读取超过 3 秒时打印 `HTTPS read failed` 和状态码，实际长度不符时打印 `HTTPS length mismatch`。每轮结束后更新心跳，约 3 秒后重试。

## 注意事项

- [nx_example_certs.h](../../common/nx_example_certs.h) 中的测试根 CA **仅限本地开发测试，严禁用于生产环境**。
