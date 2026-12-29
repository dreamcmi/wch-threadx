<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo 数据包池生命周期示例说明。 -->

# NetX Duo 数据包池生命周期（`NetX/PacketPool/Lifecycle`）

## 示例功能

演示 NetX Duo `NX_PACKET_POOL` 与 `NX_PACKET` 的完整所有权生命周期：创建小负载数据包池、申请数据包、分次 `nx_packet_data_append()` 触发多包链式拼接、整包与偏移提取校验、链式拷贝 `nx_packet_copy()`、空池耗尽（`NX_NO_PACKET`）处理，以及通过 `nx_packet_pool_info_get()` 核对归还后零泄漏。

## 主要 API

- `nx_packet_pool_create()` / `nx_packet_pool_info_get()`
- `nx_packet_allocate()` / `nx_packet_release()`
- `nx_packet_data_append()` / `nx_packet_data_retrieve()` / `nx_packet_data_extract_offset()`
- `nx_packet_copy()` / `nx_packet_length_get()`

## 依赖组件

- ThreadX
- NetX Duo

## 必要配置宏

- `NX_IP_PERIODIC_RATE`

## 硬件要求

无外设依赖，支持全部具备足够 RAM 的单核与双核目标。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-pool --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=NetX/PacketPool/Lifecycle -DWCH_NETX_DRIVER=RAM
cmake --build build/examples/nx-pool

cmake --preset dual-release -DWCH_EXAMPLE=NetX/PacketPool/Lifecycle
cmake --build --preset dual-release
```

## 预期运行结果

- 依次输出 `init`、`after_alloc`、`after_chained_append`、`after_copy`、`after_release`、`exhausted`、`restored` 各阶段的包池空闲数变化。
- 最终打印 `packet pool lifecycle verification PASSED`，`free` 包数与 `total` 完全一致。

## 注意事项

- 释放链式数据包时，只需对头包调用一次 `nx_packet_release(head)`，NetX Duo 会自动沿 `nx_packet_next` 归还整条链表；切勿对同一指针重复释放。
- 任何发送类 API 失败后，数据包所有权仍属于调用者，必须显式释放，否则会造成包池永久泄漏。
