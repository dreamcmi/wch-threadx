<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo UDP IGMP 组播示例说明。 -->

# NetX Duo UDP IGMP 组播收发（`NetX/UDP/Multicast`）

## 示例功能

演示 NetX Duo IPv4 IGMP 组播管理：启用 IGMP 与本地回环、加入组播组 `224.0.1.55`、向 `224.0.1.55:5011` 发送并接收组播 UDP 数据报，以及周期演练 `nx_igmp_multicast_leave()` 退组与重新入组。

## 主要 API

- `nx_igmp_enable()` / `nx_igmp_loopback_enable()`
- `nx_igmp_multicast_join()` / `nx_igmp_multicast_leave()`
- `nx_igmp_info_get()`
- `nx_udp_socket_send()` / `nx_udp_socket_receive()`
- `nx_udp_socket_info_get()` / `nx_packet_pool_info_get()`

## 依赖组件

- ThreadX
- NetX Duo（IGMP + 网卡组播 MAC 过滤）

## 必要配置宏

- `WCH_NETX_MULTICAST`（构建系统为本示例自动定义，开启 WCH ETH 驱动组播 MAC 过滤）
- `NX_IP_PERIODIC_RATE`

## 硬件要求

- 支持片上 ETH（CH32V307VC、CH32V317WC、CH32H417QEU6）与 RAM 虚拟驱动；因启用 `nx_igmp_loopback_enable()`，离线单板也可自收自发验证组播链路。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-mcast --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/UDP/Multicast
cmake --build build/examples/nx-mcast

cmake --preset dual-release -DWCH_EXAMPLE=NetX/UDP/Multicast -DWCH_NETX_DRIVER=ETH
cmake --build --preset dual-release
```

## 预期运行结果

- 启动后加入 `224.0.1.55:5011`，每秒发出组播数据并通过回环收到 `WCH-NetX-Multicast-Data`。
- 每约 20 ms 最多接收 6 个数据报，按源地址区分本机回环与外部流量。每轮打印两类累计数 `loop` 和 `remote`、排队数 `queued`、累计丢包数 `dropped` 及主包池空闲数/总数 `pool`。
- 可从对端每隔 50 ms 向组播地址发一个报文，共发 12 个，观察 `remote` 增量、队列排空及包池余量恢复。每 5 轮打印一次 `left group` 与 `re-joined group`。

## 注意事项

- 在真实 WCH ETH 驱动下，必须定义 `WCH_NETX_MULTICAST` 以启用 `01:00:5e` 组播硬件地址过滤；本仓 `cmake/examples.cmake` 已自动为本示例装配该宏。
