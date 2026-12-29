<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo TCP 多连接并发服务示例说明。 -->

# NetX Duo TCP 多连接并发监听（`NetX/TCP/MultiConnection`）

## 示例功能

演示如何用单个工作线程和事件标志组（`TX_EVENT_FLAGS_GROUP`）管理多个 `NX_TCP_SOCKET`（默认 3 路并发）共享同一监听端口 `5008`：当监听套接字接纳新客户端后，立即将下一个空闲套接字通过 `nx_tcp_server_socket_relisten()` 挂回监听队列，实现低内存占用的多连接并发回显。

## 主要 API

- `nx_tcp_server_socket_listen()` / `nx_tcp_server_socket_relisten()`
- `nx_tcp_server_socket_accept()` / `nx_tcp_server_socket_unaccept()`
- `nx_tcp_socket_receive_notify()` / `nx_tcp_socket_window_update_notify_set()`
- `nx_tcp_socket_info_get()`
- `tx_event_flags_set()` / `tx_event_flags_get()`

## 依赖组件

- ThreadX
- NetX Duo

## 必要配置宏

- `NX_IP_PERIODIC_RATE`
- `WCH_NETX` 或 `WCH_NETX_USE_RAM_DRIVER`

## 硬件要求

- 实板接入局域网后，可在主机同时打开 3 个终端执行 `nc 192.168.41.7 5008` 验证并发收发。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-tcp-multi --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/TCP/MultiConnection
cmake --build build/examples/nx-tcp-multi

cmake --preset dual-release -DWCH_EXAMPLE=NetX/TCP/MultiConnection -DWCH_NETX_DRIVER=ETH
cmake --build --preset dual-release
```

## 预期运行结果

- 依次接入 3 个客户端时日志分别打印 `slot 0/1/2 connected`。握手和发送均使用 `NX_NO_WAIT`，每轮每个槽最多回显一包，窗口不足时保留未发数据，其他连接继续收发。
- 若连接请求中途取消或 200 ms 内未完成握手，服务端回收该槽位并继续监听。可在一次连接中途取消后重新接入 3 个客户端验证。
- 让一个客户端持续发送并暂停读取，另两路应能同时回显。发送窗口恢复后继续发送待发数据。单包阻塞约 500 ms 仍未成功则关闭该连接，正常断开时最多等待 20 ms 的 FIN 应答。
- 任一客户端断开后槽位自动归还，若之前所有槽位均满则立即恢复监听以接纳排队中的新连接。

## 注意事项

- NetX Duo 的 `listen`、`receive_notify`、`disconnect` 回调均在 IP 线程上下文执行，切勿在回调内直接调用阻塞型收发或 `accept()` API，应通过事件标志或消息队列转交工作线程处理。
