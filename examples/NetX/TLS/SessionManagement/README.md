<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Secure TLS 会话生命周期管理示例说明。 -->

# NetX Secure TLS 会话生命周期管理（`NetX/TLS/SessionManagement`）

## 示例功能

演示原始 NetX Secure TLS 1.2 服务端会话的完整生命周期：动态核算加密元数据大小（`nx_secure_tls_metadata_size_calculate()`）、创建 TLS 会话、绑定 P-256 椭圆曲线与记录重组缓冲、加载服务端证书与私钥、在 TCP 8443 端口完成握手、收发加密回显，最后通过 `nx_secure_tls_session_end()` 发送 `close_notify` 告警并复位会话以便复用。

## 主要 API

- `nx_secure_tls_initialize()` / `nx_secure_tls_metadata_size_calculate()`
- `nx_secure_tls_session_create()` / `nx_secure_tls_ecc_initialize()`
- `nx_secure_tls_session_packet_buffer_set()` / `nx_secure_tls_local_certificate_add()`
- `nx_secure_tls_session_start()` / `nx_secure_tls_packet_allocate()`
- `nx_secure_tls_session_receive()` / `nx_secure_tls_session_send()`
- `nx_secure_tls_session_end()` / `nx_secure_tls_session_reset()`

## 依赖组件

- ThreadX
- NetX Duo + NetX Secure TLS + NetX Crypto

## 必要配置宏

- `NX_SECURE_ENABLE` / `NX_SECURE_ENABLE_ECC_CIPHERSUITE` / `NX_SECURE_ENABLE_AEAD_CIPHER`（构建系统自动启用）

## 硬件要求

- 需 64 KiB 以上 RAM（推荐 CH32H417QEU6 或 CH32V407）。
- 实板运行后，主机可使用 `openssl s_client -connect 192.168.41.7:8443 -tls1_2` 连接并交互测试回显，输入 `Q` 观察 `close_notify` 优雅关闭流程。

## 初始化及运行方法

```powershell
cmake --preset dual-release -DWCH_EXAMPLE=NetX/TLS/SessionManagement -DWCH_NETX_DRIVER=ETH
cmake --build --preset dual-release

cmake -G Ninja -B build/examples/nx-tls-sess-ram --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v407vet6 -DWCH_EXAMPLE=NetX/TLS/SessionManagement -DWCH_NETX_DRIVER=RAM
cmake --build build/examples/nx-tls-sess-ram
```

## 预期运行结果

- 启动时打印 `TLS metadata required=... B` 与 `TLS 1.2 echo server ready on 192.168.41.7:8443`。
- 客户端完成握手并发送文本后实时回显；关闭连接时打印 `TLS alert received` 并自动重新监听。
- 服务端按偏移从接收包链提取数据，每块最多 256 B。客户端可依次发送 255、256、257 和 1024 B 的不同数据，每次循环读满对应长度并逐字节比较。一次发送的内容可能分多条 TLS 记录返回。提取或回发失败时会输出 `TLS echo failed` 并结束本次会话。

## 注意事项

- TLS 发送数据包必须使用 `nx_secure_tls_packet_allocate()` 分配，以预留 TLS 记录头、显式 IV 与 AEAD 认证标签所需的头部/尾部空间。
- [nx_example_certs.h](../../common/nx_example_certs.h) 证书私钥**仅限本地开发测试，严禁用于生产环境**。
