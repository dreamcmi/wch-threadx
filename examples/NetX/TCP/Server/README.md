<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo TCP Server 回显示例说明。 -->

# NetX Duo TCP Server 回显服务（`NetX/TCP/Server`）

## 示例功能

演示 NetX Duo 标准 TCP 服务端模型：监听 `5007` 端口、接受客户端连接、通过复用 `NX_PACKET` 零拷贝回显收到的数据流，并在连接结束后按 `disconnect -> unaccept -> relisten` 顺序复用到下一条连接。

## 主要 API

- `nx_tcp_server_socket_listen()`
- `nx_tcp_server_socket_accept()`
- `nx_tcp_socket_receive()` / `nx_tcp_socket_send()`
- `nx_tcp_socket_disconnect()`
- `nx_tcp_server_socket_unaccept()` / `nx_tcp_server_socket_relisten()`

## 依赖组件

- ThreadX
- NetX Duo

## 必要配置宏

- `NX_IP_PERIODIC_RATE`
- `WCH_NETX` 或 `WCH_NETX_USE_RAM_DRIVER`

## 硬件要求

- 真实 WCH ETH 模式下，主机设为 `192.168.41.8/24` 后可用 `nc 192.168.41.7 5007` 或 Python socket 客户端连接并收发回显。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-tcp-srv --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/TCP/Server
cmake --build build/examples/nx-tcp-srv

cmake --preset dual-release -DWCH_EXAMPLE=NetX/TCP/Server
cmake --build --preset dual-release
```

## 预期运行结果

- 启动后打印 `TCP echo server listening on 192.168.41.7:5007`。
- 客户端连入并发送任意文本后原样回显；断开后服务端自动回到监听态接受后续连接。

## 注意事项

- 当监听队列中已有挂起连接时，`nx_tcp_server_socket_relisten()` 会返回 `NX_CONNECTION_PENDING`，此时可直接进入下一轮 `accept()`，不可将其视为错误。
- 回显复用接收包时，仅在 `nx_tcp_socket_send()` 返回失败时调用 `nx_packet_release()`。
