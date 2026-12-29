<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo UDP Client 示例说明。 -->

# NetX Duo UDP Client（`NetX/UDP/Client`）

## 示例功能

演示 NetX Duo UDP 客户端的完整收发流程：启用 UDP、创建套接字并绑定动态端口（`NX_ANY_PORT`）、周期向目标服务端（默认 `192.168.41.8:5007`）发送数据报，并带超时接收和解析服务端应答。

## 主要 API

- `nx_udp_enable()`
- `nx_udp_socket_create()` / `nx_udp_socket_bind()` / `nx_udp_socket_port_get()`
- `nx_udp_socket_send()` / `nx_udp_socket_receive()`
- `nx_udp_source_extract()`

## 依赖组件

- ThreadX
- NetX Duo

## 必要配置宏

- `NX_IP_PERIODIC_RATE`
- `WCH_NETX` 或 `WCH_NETX_USE_RAM_DRIVER`

## 硬件要求

- 实板接入局域网并在主机 `192.168.41.8` 启动 UDP 5007 回显服务，即可看到往返收发日志。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-udp-cli --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/UDP/Client
cmake --build build/examples/nx-udp-cli

cmake --preset dual-release -DWCH_EXAMPLE=NetX/UDP/Client
cmake --build --preset dual-release
```

## 预期运行结果

- 启动后打印动态分配的本地 UDP 端口号。
- 每秒发送一条 UDP 报文；收到回包时打印对端 IP、端口、长度与内容，无回包时超时继续下一轮且无包池泄漏。

## 注意事项

- UDP 申请数据包必须传入 `NX_UDP_PACKET` 偏移类型，为底层以太网头、IP 头和 UDP 头预留前置空间。
