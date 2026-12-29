<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo UDP 广播收发示例说明。 -->

# NetX Duo UDP 广播收发（`NetX/UDP/Broadcast`）

## 示例功能

演示局域网设备发现场景常用的 UDP 广播通信：绑定固定端口 `5010`，每 2 秒交替发送受限广播（`255.255.255.255`）与子网定向广播（默认 `192.168.41.255`），并持续监听同端口收到的局域网广播报文。

## 主要 API

- `nx_udp_enable()`
- `nx_udp_socket_create()` / `nx_udp_socket_bind()`
- `nx_udp_socket_send()`（目的 IP 传入广播地址）
- `nx_udp_socket_receive()` / `nx_udp_source_extract()`

## 依赖组件

- ThreadX
- NetX Duo

## 必要配置宏

- `NX_IP_PERIODIC_RATE`
- `WCH_NETX` 或 `WCH_NETX_USE_RAM_DRIVER`

## 硬件要求

- 实板接入局域网后，主机可用 Wireshark 或 Python UDP 套接字监听 `0.0.0.0:5010` 收到板卡发出的广播包，并向 `192.168.41.255:5010` 回发广播报文。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-udp-bcast --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/UDP/Broadcast
cmake --build build/examples/nx-udp-bcast

cmake --preset dual-release -DWCH_EXAMPLE=NetX/UDP/Broadcast
cmake --build --preset dual-release
```

## 预期运行结果

- 每 2 秒交替输出发送至 `255.255.255.255:5010` 与 `192.168.41.255:5010` 的广播日志。
- 收到同网段主机的广播报文时打印发送方 IP、端口及内容。

## 注意事项

- 受限广播 `255.255.255.255` 不会被路由器跨网段转发；子网定向广播仅在当前二层子网内有效，且设备发送前无需先解析广播地址的 ARP（NetX Duo 自动填充目的 MAC `ff:ff:ff:ff:ff:ff`）。
