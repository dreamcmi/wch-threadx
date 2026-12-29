<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo TCP Client 示例说明。 -->

# NetX Duo TCP Client（`NetX/TCP/Client`）

## 示例功能

演示 NetX Duo TCP 客户端完整生命周期：创建套接字、绑定临时本地端口（`NX_ANY_PORT`）、主动连接远端服务端（默认 `192.168.41.8:5007`）、申请数据包发送文本消息、超时接收回显应答、优雅关闭（`nx_tcp_socket_disconnect()`）并解绑删除套接字。

## 主要 API

- `nx_tcp_enable()`
- `nx_tcp_socket_create()` / `nx_tcp_socket_delete()`
- `nx_tcp_client_socket_bind()` / `nx_tcp_client_socket_unbind()`
- `nx_tcp_client_socket_connect()` / `nx_tcp_socket_disconnect()`
- `nx_tcp_socket_send()` / `nx_tcp_socket_receive()`

## 依赖组件

- ThreadX
- NetX Duo

## 必要配置宏

- `NX_IP_PERIODIC_RATE`
- `WCH_NETX` 或 `WCH_NETX_USE_RAM_DRIVER`

## 硬件要求

- 实板接入局域网（本机 `192.168.41.7/24`）并在对端主机 `192.168.41.8` 上启动 TCP 5007 端口回显服务（如 `ncat -l 5007 --keep-open --exec "/bin/cat"` 或 Python 回显脚本）。
- 无外部服务端或使用 RAM 驱动时，连接超时后按 2 秒周期安全重试且不会泄漏包池。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-tcp-cli --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/TCP/Client
cmake --build build/examples/nx-tcp-cli

cmake --preset dual-release -DWCH_EXAMPLE=NetX/TCP/Client -DWCH_NETX_DRIVER=ETH
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮请求后等待约 2 秒再发起下一轮，`example_count` 记录尝试轮次。发送成功后，在 2 秒总超时内累计收满 32 B 且逐字节相同才打印 `echo rx (32 B)`。
- 对端可以分两次延迟回显以验证分段接收。只发前缀再关闭、超时未收齐、内容或包长异常时，分别打印 `closed early`、`timeout`、`echo mismatch`。
- 服务端未启动时打印 `connect ... failed` 并干净释放套接字后继续重试。

## 注意事项

- `nx_tcp_socket_send()` 返回 `NX_SUCCESS` 后数据包所有权转移给协议栈，不可再释放；返回失败时调用者必须调用 `nx_packet_release()`。
