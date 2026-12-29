<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo UDP Server 回显示例说明。 -->

# NetX Duo UDP Server 回显服务（`NetX/UDP/Server`）

## 示例功能

演示 NetX Duo UDP 服务端模型：绑定端口 `5007`，等待接收客户端 UDP 数据报，通过 `nx_udp_source_extract()` 解析源 IP 与源端口，并直接复用接收包原路零拷贝回显。

## 主要 API

- `nx_udp_enable()`
- `nx_udp_socket_create()` / `nx_udp_socket_bind()`
- `nx_udp_socket_receive()`
- `nx_udp_source_extract()`
- `nx_udp_socket_send()`

## 依赖组件

- ThreadX
- NetX Duo

## 必要配置宏

- `NX_IP_PERIODIC_RATE`
- `WCH_NETX` 或 `WCH_NETX_USE_RAM_DRIVER`

## 硬件要求

- 实板接入局域网（`192.168.41.7/24`）后，主机可使用 `nc -u 192.168.41.7 5007` 发送数据并观察回显。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-udp-srv --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/UDP/Server
cmake --build build/examples/nx-udp-srv

cmake --preset dual-release -DWCH_EXAMPLE=NetX/UDP/Server
cmake --build --preset dual-release
```

## 预期运行结果

- 启动后日志打印 `UDP echo server bound to 192.168.41.7:5007`。
- 收到任意 UDP 数据报后立刻回发至原地址和端口，并递增 `example_count`。

## 注意事项

- 复用接收包回显时，必须在 `nx_udp_socket_send()` 之前调用 `nx_udp_source_extract()`（因为发送成功后数据包已交由协议栈管理，不可再访问其内容）。
