<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo TCP 断线检测与指数退避自动重连示例说明。 -->

# NetX Duo TCP 自动重连与指数退避（`NetX/TCP/AutoReconnect`）

## 示例功能

演示工业与物联网设备常用的 TCP 长连接保活和自愈机制：结合断线回调（`tcp_disconnect_callback`）、套接字状态查询（`nx_tcp_socket_info_get()`）和物理链路状态检测断线；在断开后执行完整的 `disconnect -> unbind -> delete` 清理流程，并按指数退避（1s → 2s → 4s → 8s → 16s 上限）自动重连，连上后立即将退避时间复位。

## 主要 API

- `nx_tcp_socket_create()`（注册断线回调）
- `nx_tcp_socket_info_get()`
- `nx_tcp_client_socket_connect()` / `nx_tcp_socket_disconnect()`
- `nx_tcp_client_socket_unbind()` / `nx_tcp_socket_delete()`

## 依赖组件

- ThreadX
- NetX Duo

## 必要配置宏

- `NX_IP_PERIODIC_RATE`
- `WCH_NETX` 或 `WCH_NETX_USE_RAM_DRIVER`

## 硬件要求

- 实板接入局域网并在主机 `192.168.41.8:5007` 启停 TCP 服务，或插拔网线观察自动检测断线与重连恢复。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-tcp-recon --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/TCP/AutoReconnect
cmake --build build/examples/nx-tcp-recon

cmake --preset dual-release -DWCH_EXAMPLE=NetX/TCP/AutoReconnect
cmake --build --preset dual-release
```

## 预期运行结果

- 服务端离线时，日志依次显示 `backoff=1000ms`、`2000ms`、`4000ms`、`8000ms`、`16000ms`。
- 服务端恢复后自动连接成功并持续发送 `PING`，随后若主动关闭服务端会立即打印 `disconnect detected` 并安全重建连接。

## 注意事项

- 重连失败后务必完成 `disconnect -> unbind -> delete`，避免客户端端口或控制块长期滞留。
