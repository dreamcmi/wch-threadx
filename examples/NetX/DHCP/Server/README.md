<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo DHCP Server 示例说明。 -->

# NetX Duo DHCP Server（`NetX/DHCP/Server`）

## 示例功能

演示如何在 WCH MCU 上搭建嵌入式 DHCPv4 服务端：配置静态服务端地址 `192.168.41.7/24`，注册 `192.168.41.100 ~ 192.168.41.115` 可分配地址池并下发掩码、网关及 DNS 参数，周期统计已分配租约数与收到的 DISCOVER/REQUEST 报文数。

## 主要 API

- `nx_dhcp_server_create()`
- `nx_dhcp_create_server_ip_address_list()`
- `nx_dhcp_set_interface_network_parameters()`
- `nx_dhcp_server_start()`

## 依赖组件

- ThreadX
- NetX Duo + `dhcp` Addon

## 必要配置宏

- `NX_IP_PERIODIC_RATE`
- `WCH_NETX` 或 `WCH_NETX_USE_RAM_DRIVER`

## 硬件要求

- **请在独立直连网段测试**（如 PC 网口直连开发板，或两块开发板直连：一块运行 `DHCP/Server`，另一块运行 `DHCP/Client`），切勿直接接入办公或家庭主路由器局域网以免产生双 DHCP 冲突。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-dhcp-srv --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/DHCP/Server
cmake --build build/examples/nx-dhcp-srv

cmake --preset dual-release -DWCH_EXAMPLE=NetX/DHCP/Server
cmake --build --preset dual-release
```

## 预期运行结果

- 启动后日志输出 `DHCP server 192.168.41.7 started, pool=192.168.41.100..192.168.41.115 (16 addrs)`。
- 客户端发出 DHCP 请求并拿到租约后，`clients`、`discover`、`req` 计数递增。

## 注意事项

- 主数据包池负载必须至少满足 `NX_DHCP_MINIMUM_PACKET_PAYLOAD`（约 592 字节）；本示例默认配置已满足要求。
