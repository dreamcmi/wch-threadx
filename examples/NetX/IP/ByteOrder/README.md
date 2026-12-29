<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo 网络字节序转换示例说明。 -->

# NetX Duo 网络字节序转换（`NetX/IP/ByteOrder`）

## 示例功能

演示在小端 RISC-V（`NX_LITTLE_ENDIAN`）平台上使用 NetX Duo 的 `IP_ADDRESS()`、`NX_CHANGE_ULONG_ENDIAN()`、`NX_CHANGE_USHORT_ENDIAN()` 以及 `htons()`/`htonl()`/`ntohs()`/`ntohl()` 构造与解析大端网络字节序二进制协议头，并通过 `NX_PACKET` 打包、提取完成端到端断言校验。

## 主要 API

- `IP_ADDRESS(a, b, c, d)`
- `NX_CHANGE_ULONG_ENDIAN()` / `NX_CHANGE_USHORT_ENDIAN()`
- `htons()` / `htonl()` / `ntohs()` / `ntohl()`
- `nx_packet_allocate()` / `nx_packet_data_append()` / `nx_packet_data_retrieve()` / `nx_packet_release()`

## 依赖组件

- ThreadX
- NetX Duo

## 必要配置宏

- `NX_LITTLE_ENDIAN`（青稞 RV32 端口 `nx_port.h` 默认定义为 `1`）

## 硬件要求

无外设依赖，支持全部具备足够 RAM 的单核（可配 `-DWCH_NETX_DRIVER=RAM`）与双核目标。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-endian --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=NetX/IP/ByteOrder -DWCH_NETX_DRIVER=RAM
cmake --build build/examples/nx-endian

cmake --preset dual-release -DWCH_EXAMPLE=NetX/IP/ByteOrder
cmake --build --preset dual-release
```

## 预期运行结果

- 日志输出主机字节序与线路大端字节序对比，并打印 `byte-order conversion self-test PASSED`。
- 随后每 1 秒递增 `example_count`。

## 注意事项

- NetX Duo API 参数中的 IPv4 地址（如 `nx_ip_create()`、`nx_udp_socket_send()`）和端口号统一使用**主机字节序**；应用层写入数据包载荷中的自定义二进制字段须自行转换为网络大端字节序。
- `NX_CHANGE_ULONG_ENDIAN(x)` 与 `NX_CHANGE_USHORT_ENDIAN(x)` 会**原地修改**传入变量，不能对常量或表达式直接调用。
