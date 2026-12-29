<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo 协议栈初始化与静态 IPv4 配置示例说明。 -->

# NetX Duo 静态 IPv4 初始化（`NetX/IP/InitStaticIPv4`）

## 示例功能

演示 Eclipse NetX Duo 最小可用的协议栈启动流程：完成 `nx_system_initialize()`、数据包池创建、IP 实例创建、静态 IPv4 地址/掩码/默认网关配置、ARP 与 ICMP 启用、接口信息回读以及周期链路轮询与 IP 统计输出。

## 主要 API

- `nx_system_initialize()`
- `nx_packet_pool_create()`
- `nx_ip_create()`
- `nx_ip_gateway_address_set()`
- `nx_arp_enable()` / `nx_icmp_enable()`
- `nx_ip_address_get()` / `nx_ip_interface_info_get()` / `nx_ip_info_get()`

## 依赖组件

- ThreadX
- NetX Duo（核心协议栈）

## 必要配置宏

- `NX_IP_PERIODIC_RATE`（默认等于 `TX_TIMER_TICKS_PER_SECOND`）
- `WCH_NETX`（真实 WCH ETH 驱动）或 `WCH_NETX_USE_RAM_DRIVER`（RAM 虚拟驱动）

## 硬件要求

- CH32V307VC、CH32V317WC、CH32H417QEU6 默认启用片上 ETH；接入网线后可在主机 `ping 192.168.41.7` 验证连通性。
- 其他单核或无网口目标可通过 `-DWCH_NETX_DRIVER=RAM` 使用官方 RAM 虚拟驱动运行。

## 初始化及运行方法

```powershell
# 单核 CH32V307VC（默认 ETH 驱动）
cmake -G Ninja -B build/examples/nx-init-v4 --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/IP/InitStaticIPv4
cmake --build build/examples/nx-init-v4

# 单核 RAM 虚拟驱动（无网口 MCU 通用）
cmake -G Ninja -B build/examples/nx-init-v4-ram --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=NetX/IP/InitStaticIPv4 -DWCH_NETX_DRIVER=RAM
cmake --build build/examples/nx-init-v4-ram

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=NetX/IP/InitStaticIPv4
cmake --build --preset dual-release
```

## 预期运行结果

- 启动后日志打印驱动类型、接口名、MTU、静态 IPv4 地址（默认 `192.168.41.7`）、子网掩码（`255.255.255.0`）、默认网关（`192.168.41.1`）及 MAC 地址。
- 每秒打印一次 `link` 状态与 `tx`/`rx` 包计数，同时更新 `example_count`。
- 实板接入局域网（主机设为同网段如 `192.168.41.8/24`）后可执行 `ping 192.168.41.7` 收到 ICMP 应答。

## 注意事项

- `nx_system_initialize()` 必须在调用其他任何 NetX Duo API 之前完成。
- 使用真实 WCH ETH 驱动时，主包池缓冲区须附加 `NX_EXAMPLE_DMA`（即 `WCH_NETX_DMA`）并周期调用 `nx_example_link_poll()` 推进 PHY 协商。
