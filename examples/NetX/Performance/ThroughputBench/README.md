<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo TCP/UDP 吞吐性能测试与直连回显服务说明。 -->

# NetX Duo TCP/UDP 吞吐性能基准（`NetX/Performance/ThroughputBench`）

## 示例功能

面向 CH32V307、CH32V317 与 CH32H417 的 TCP、UDP 与 ICMP 回显基准（兼容短别名 `-DWCH_EXAMPLE=netx`）。按芯片 RAM 与网口速率配置包池与 TCP 窗口。TCP 5007 与 UDP 5007 由两个同优先级线程按 1 个节拍轮转，UDP 线程同时约每 10 ms 轮询 PHY。RAM 虚拟驱动下自动运行环回吞吐自测。

## 主要 API

- `nx_packet_pool_low_watermark_set()` / `nx_ip_auxiliary_packet_pool_set()`
- `nx_tcp_server_socket_listen()` / `nx_tcp_server_socket_accept()` / `nx_tcp_socket_send()`
- `nx_udp_socket_receive()` / `nx_udp_source_extract()` / `nx_udp_socket_send()`
- `nx_ip_driver_direct_command(..., WCH_NETX_POLL, ...)`

## 依赖组件

- ThreadX
- NetX Duo（双包池 + 低水位保护 + 硬件接收校验和卸载）

## 必要配置宏

- `WCH_NETX` / `NX_ENABLE_DUAL_PACKET_POOL` / `NX_ENABLE_LOW_WATERMARK`（ETH 驱动构建自动开启）
- `WCH_NETX_V317`（CH32V317 RMII 100M 自动开启）

## 硬件要求

- CH32V307VC（10M 内置 PHY）、CH32V317WC（100M RMII）或 CH32H417QEU6（10/100M 内置 PHY）网线直连测试主机（主机 `192.168.41.8/24`，板卡默认 `192.168.41.7/24`，端口 `5007`）。
- 其他无网口目标可通过 `-DWCH_NETX_DRIVER=RAM` 运行本地软件环回基准。

## 初始化及运行方法

```powershell
# 单核 CH32V307VC / CH32V317WC 预设（映射至本示例）
cmake --preset single-netx
cmake --build --preset single-netx

cmake --preset single-netx-v317
cmake --build --preset single-netx-v317

# 双核 CH32H417QEU6 预设
cmake --preset dual-netx
cmake --build --preset dual-netx

# 无网口目标 RAM 环回基准
cmake -G Ninja -B build/examples/nx-bench-ram --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=NetX/Performance/ThroughputBench -DWCH_NETX_DRIVER=RAM
cmake --build build/examples/nx-bench-ram
```

## 预期运行结果

- 主机持续向 `192.168.41.7:5007` 发送数据时，板端约每 2 秒报告成功提交回显的 TCP、UDP 吞吐率（`KiB/s`）、TCP 累计字节数和 UDP 累计包数。实际接收量和丢包率由主机另行统计。
- 速率按 32 位无符号字节计数差和实际采样间隔作 64 位乘除。2 秒内回显 5 MiB 对应 2560 KiB/s。
- RAM 虚拟驱动下启动即输出 `RAM loopback bench: 32768 B in ... us (~... KiB/s)`。

## 注意事项

- 真实 ETH 模式下启用双包池与低水位线保护，确保突发发送大流量时保留足够控制包发送 TCP ACK 和换包接收。
- 默认构建未携带额外计时探针；需高精度统计 P50/P99 时延请配合主机端抓包或独立计时脚本。
