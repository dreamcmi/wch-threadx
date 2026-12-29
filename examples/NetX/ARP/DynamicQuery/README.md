<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo ARP 静态表项与动态查询示例说明。 -->

# NetX Duo ARP 静态表项与动态查询（`NetX/ARP/DynamicQuery`）

## 示例功能

演示 NetX Duo ARP 子系统的启用与表项管理：添加静态 ARP 映射、设置动态 ARP 表项、按 IP/MAC 双向查找、批量失效动态表项（保留静态表项）、删除静态表项、发送免费 ARP 以及周期查询局域网对端（`NX_EX_PEER_IP`）的 ARP 解析结果。

## 主要 API

- `nx_arp_enable()`
- `nx_arp_static_entry_create()` / `nx_arp_static_entry_delete()`
- `nx_arp_dynamic_entry_set()` / `nx_arp_dynamic_entries_invalidate()`
- `nx_arp_entry_delete()`
- `nx_arp_hardware_address_find()` / `nx_arp_ip_address_find()`
- `nx_arp_gratuitous_send()` / `nx_arp_info_get()`

## 依赖组件

- ThreadX
- NetX Duo

## 必要配置宏

- `NX_IP_PERIODIC_RATE`
- `WCH_NETX` 或 `WCH_NETX_USE_RAM_DRIVER`

## 硬件要求

- 支持片上 ETH（CH32V307VC、CH32V317WC、CH32H417QEU6）与 RAM 虚拟驱动。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-arp --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/ARP/DynamicQuery
cmake --build build/examples/nx-arp

cmake --preset dual-release -DWCH_EXAMPLE=NetX/ARP/DynamicQuery
cmake --build --preset dual-release
```

## 预期运行结果

- 启动时先按 IP 和 MAC 双向核对动态映射。批量失效后，示例确认动态表项已移除、静态 MAC 保持不变，最后删除并复查静态表项。
- 若没有其他设备触发 ARP 学习，`after_insert`、`after_invalidate_dyn`、`after_cleanup` 三阶段的静态和动态表项数依次为 `1/1`、`1/0`、`0/0`。
- 实板连接到局域网且主机（`192.168.41.8`）向板卡发送流量或响应 ARP 后，日志打印解析到的对端 MAC 地址。

## 注意事项

- 在 NetX Duo `v6.5.2.202603b_rel` 中，批量失效会把动态表项移出活跃表，但保留池槽内的 IP 和 MAC。即使活跃动态表项数为零，两个地址查询 API 仍可能先匹配池首的旧值。示例用 `nx_arp_entry_delete()` 按 IP 检查活跃表，严格要求返回 `NX_ENTRY_NOT_FOUND`。若还能删除该表项，自测会触发断言。
- 运行时请在同一子网内预留 `192.168.41.100` 和 `192.168.41.101` 给示例，避免其他设备在自测期间重新写入这两条映射。
- ARP 缓存缓冲区须按 `sizeof(NX_ARP)` 估算容量并 4 字节对齐，若容量不足会导致频繁淘汰或映射失败。
