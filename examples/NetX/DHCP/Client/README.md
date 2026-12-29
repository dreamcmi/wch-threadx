<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo DHCP Client 示例说明。 -->

# NetX Duo DHCP Client（`NetX/DHCP/Client`）

## 示例功能

演示如何以 `0.0.0.0` 初始化 IP 实例并启动 NetX Duo DHCP Client 动态获取 IPv4 地址、子网掩码、默认网关与 DNS 服务器地址，同时通过状态变更回调跟踪 `INIT -> SELECTING -> REQUESTING -> BOUND` 状态机转换。

## 主要 API

- `nx_dhcp_create()` / `nx_dhcp_packet_pool_set()`
- `nx_dhcp_state_change_notify()`
- `nx_dhcp_start()`
- `nx_ip_status_check()`（检测 `NX_IP_ADDRESS_RESOLVED`）
- `nx_dhcp_server_address_get()` / `nx_dhcp_user_option_retrieve()`

## 依赖组件

- ThreadX
- NetX Duo + `dhcp` Addon

## 必要配置宏

- `NX_DHCP_CLIENT_USER_CREATE_PACKET_POOL`（`cmake/netx-addons.cmake` 自动启用）
- `NX_IP_PERIODIC_RATE`

## 硬件要求

- 将开发板接入带 DHCP 服务器（如路由器或运行 `NetX/DHCP/Server` 的对端板）的局域网即可自动获取地址。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-dhcp-cli --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/DHCP/Client
cmake --build build/examples/nx-dhcp-cli

cmake --preset dual-release -DWCH_EXAMPLE=NetX/DHCP/Client
cmake --build --preset dual-release
```

## 预期运行结果

- 进入 `BOUND` 后输出分配到的 IPv4、掩码、默认网关和 DHCP 服务器地址。若服务端通过选项 6 下发 1 至 4 个 DNS 地址，示例打印第一个地址。下发单个地址 `192.168.41.8` 时应看到 `DHCP DNS server=192.168.41.8 (opt_bytes=4)`。
- 续租或重绑定期间，旧地址仍可能有效。应用每 50 ms 读取最新状态和变更序号，只有再次进入 `BOUND` 且地址已生效才输出新租约。一次轮询之间完成的中间状态可能不会逐条显示。
- 在无 DHCP 服务器的孤立网络或 RAM 驱动模式下，客户端保持周期发送 DHCPDISCOVER 等待租约且不阻塞系统心跳。

## 注意事项

- 本仓启用了 `NX_DHCP_CLIENT_USER_CREATE_PACKET_POOL` 以节省内存，因此必须在 `nx_dhcp_start()` 前显式调用 `nx_dhcp_packet_pool_set()`。
- `nx_dhcp_user_option_retrieve()` 已将 DNS 地址按主机字节序写入 `ULONG` 数组。直接将数组元素传给 `nx_example_format_ipv4()`，再次按网络字节序转换会颠倒小端设备上的地址。
