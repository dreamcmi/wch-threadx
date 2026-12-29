<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo ICMP Ping 示例说明。 -->

# NetX Duo ICMP Ping（`NetX/ICMP/Ping`）

## 示例功能

演示如何启用 NetX Duo ICMP 模块，周期发送带载荷的 ICMP Echo Request（`nx_icmp_ping()`），解析应答数据、校验载荷一致性、计算往返时延（RTT）并统计收发计数。

## 主要 API

- `nx_icmp_enable()`
- `nx_icmp_ping()`
- `nx_icmp_info_get()`
- `nx_packet_data_retrieve()` / `nx_packet_release()`

## 依赖组件

- ThreadX
- NetX Duo

## 必要配置宏

- `NX_IP_PERIODIC_RATE`
- `WCH_NETX` 或 `WCH_NETX_USE_RAM_DRIVER`

## 硬件要求

- 真实 WCH ETH 驱动默认向对端主机 `192.168.41.8` 发送 Ping（同时也可响应外部主机对 `192.168.41.7` 的 Ping）。
- RAM 虚拟驱动默认向本机地址 `192.168.41.7` 执行环回 Ping，无需外接主机即可验证完整 ICMP 流程。

## 初始化及运行方法

```powershell
# 单核 CH32V307VC（ETH）
cmake -G Ninja -B build/examples/nx-ping --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/ICMP/Ping
cmake --build build/examples/nx-ping

# 单核 RAM 驱动自环测试
cmake -G Ninja -B build/examples/nx-ping-ram --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=NetX/ICMP/Ping -DWCH_NETX_DRIVER=RAM
cmake --build build/examples/nx-ping-ram

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=NetX/ICMP/Ping
cmake --build --preset dual-release
```

## 预期运行结果

- 每秒发送一次 ICMP Echo 请求，收到应答时打印对端 IP、载荷字节数、RTT（ms）和 `match=1`。
- 同步打印 `icmp stats: sent=... recv=... timeouts=...`。

## 注意事项

- `nx_icmp_ping()` 返回 `NX_SUCCESS` 时会通过 `response_ptr` 交出应答数据包的所有权，应用层处理完成后必须调用 `nx_packet_release()` 归还包池。
