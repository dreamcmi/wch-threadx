<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo TCP 流式分段数据重组示例说明。 -->

# NetX Duo TCP 流式分段与粘包/半包重组（`NetX/TCP/SegmentedReceive`）

## 示例功能

演示如何在 TCP 字节流之上实现基于定界帧头（`[0xAA 0x55][2 字节大端长度][载荷]`）的流式重组状态机，正确处理**半包**（帧头或帧体跨多个 `NX_PACKET` 到达）与**粘包**（单个 `NX_PACKET` 内连续包含多帧）。在 RAM 驱动构建下，内置客户端线程会刻意按 3 字节与 14 字节拆分发包自动完成端到端自测。

## 主要 API

- `nx_tcp_socket_receive()`
- `nx_packet_data_extract_offset()`
- `nx_packet_release()`
- `nx_tcp_server_socket_listen()` / `nx_tcp_server_socket_accept()`

## 依赖组件

- ThreadX
- NetX Duo

## 必要配置宏

- `NX_IP_PERIODIC_RATE`
- `WCH_NETX` 或 `WCH_NETX_USE_RAM_DRIVER`

## 硬件要求

- RAM 驱动模式下无需外接主机即可自动运行半包+粘包解析演示。
- 真实 ETH 模式下监听 `192.168.41.7:5009`，可由主机任意拆分或拼接发送 `AA 55 <len_hi> <len_lo> <payload>` 帧测试。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-tcp-seg --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=NetX/TCP/SegmentedReceive -DWCH_NETX_DRIVER=RAM
cmake --build build/examples/nx-tcp-seg

cmake --preset dual-release -DWCH_EXAMPLE=NetX/TCP/SegmentedReceive
cmake --build --preset dual-release
```

## 预期运行结果

- RAM 驱动自测中依次解析出 3 帧完整消息：`ALPHA`、`BETA-123`、`GAMMA`，`example_count` 递增至 3。

## 注意事项

- 切勿假定单次 `nx_tcp_socket_receive()` 返回的数据包就是一整条应用层报文；务必配合长度前缀或分隔符做缓冲重组，且使用 `nx_packet_data_extract_offset()` 可安全遍历链式数据包。
