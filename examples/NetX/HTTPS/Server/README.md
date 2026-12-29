<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo HTTPS Server 示例说明。 -->

# NetX Duo HTTPS Server（`NetX/HTTPS/Server`）

## 示例功能

演示在嵌入式 MCU 上运行带 TLS 1.2（P-256 ECDSA + AES-128-GCM）加密保护的 NetX Web HTTPS Server（443 端口）：加载内嵌测试 X.509 服务端证书与私钥，通过 `nx_web_http_server_secure_configure()` 和 `nx_web_http_server_secure_ecc_configure()` 完成多会话 TLS 装配，并结合 FileX RAM Disk 与回调接口提供静态页面与 `/api/info` JSON 服务。

## 主要 API

- `nx_secure_tls_initialize()`
- `nx_secure_x509_certificate_initialize()`
- `nx_web_http_server_create()`
- `nx_web_http_server_secure_configure()` / `nx_web_http_server_secure_ecc_configure()`
- `nx_web_http_server_start()`

## 依赖组件

- ThreadX
- FileX（官方 `_fx_ram_driver`）
- NetX Duo + `web` Addon + NetX Secure TLS + NetX Crypto

## 必要配置宏

- `NX_WEB_HTTPS_ENABLE` / `NX_SECURE_ENABLE` / `NX_SECURE_ENABLE_ECC_CIPHERSUITE` / `NX_SECURE_ENABLE_AEAD_CIPHER`（构建系统自动启用）

## 硬件要求

- 需 64 KiB 以上 RAM（推荐 CH32H417QEU6 或 CH32V407 等大容量目标）。
- 实板运行后，主机可使用 `curl -k https://192.168.41.7/api/info` 验证（`-k` 跳过本地测试 CA 信任检查）。

## 初始化及运行方法

```powershell
cmake --preset dual-release -DWCH_EXAMPLE=NetX/HTTPS/Server
cmake --build --preset dual-release

cmake -G Ninja -B build/examples/nx-https-srv-ram --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v407vet6 -DWCH_EXAMPLE=NetX/HTTPS/Server -DWCH_NETX_DRIVER=RAM
cmake --build build/examples/nx-https-srv-ram
```

## 预期运行结果

- 启动后日志输出 `HTTPS server listening at https://192.168.41.7:443/`。
- 客户端访问 `/api/info` 或 `/` 后完成 TLS 1.2 握手并返回加密 HTTP 响应。

## 注意事项

- NetX Web HTTP Server 默认支持 `NX_WEB_HTTP_SERVER_SESSION_MAX = 2` 个并发会话，`nx_web_http_server_secure_configure()` 会把 `metadata_buffer` 和 `packet_buffer` 按会话数等分，分配缓冲区时必须乘以并发会话数。
- [nx_example_certs.h](../../common/nx_example_certs.h) 中的测试证书与私钥**仅限本地开发测试，严禁用于生产环境**。
