<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo DNS 域名解析示例说明。 -->

# NetX Duo DNS 域名解析（`NetX/DNS/Resolve`）

## 示例功能

演示 NetX Duo DNS Client 的初始化、主备 DNS 服务器列表注册，以及调用 `nxd_dns_host_by_name_get()` 解析域名（默认 `example.com`）获取 IPv4 A 记录的完整流程。

## 主要 API

- `nx_dns_create()` / `nx_dns_packet_pool_set()`
- `nx_dns_server_add()` / `nx_dns_get_serverlist_size()`
- `nxd_dns_host_by_name_get()`

## 依赖组件

- ThreadX
- NetX Duo + `dns` Addon

## 必要配置宏

- `NX_DNS_CLIENT_USER_CREATE_PACKET_POOL`（`cmake/netx-addons.cmake` 自动启用）
- `NX_IP_PERIODIC_RATE`

## 硬件要求

- 需将开发板接入可访问网关/DNS 服务器（默认主 DNS 为 `192.168.41.1`，备选 `8.8.8.8`）的局域网，或在主机上运行本地测试 DNS 服务。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-dns --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/DNS/Resolve
cmake --build build/examples/nx-dns

cmake --preset dual-release -DWCH_EXAMPLE=NetX/DNS/Resolve
cmake --build --preset dual-release
```

## 预期运行结果

- 启动后添加主/备 DNS 服务器并每 3 秒发起一次域名解析。
- DNS 服务器应答后打印 `resolved example.com -> <IPv4>`；离线环境下按超时安全返回并继续重试。

## 注意事项

- 本仓开启 `NX_DNS_CLIENT_USER_CREATE_PACKET_POOL` 复用主包池，必须先调用 `nx_dns_packet_pool_set()` 再发起查询。
- 若 DNS 服务器位于外网，必须先通过 `nx_ip_gateway_address_set()` 配置有效默认网关。
