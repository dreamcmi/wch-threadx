<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo 链路状态检测与断线恢复示例说明。 -->

# NetX Duo 链路状态检测与断线恢复（`NetX/IP/LinkStatusRecovery`）

## 示例功能

演示如何通过 `nx_ip_link_status_change_notify_set()` 注册链路变化回调并结合 `nx_ip_status_check()` 与周期 `nx_example_link_poll()` 监测网线插拔。当链路从断开恢复连通时，自动失效陈旧动态 ARP 缓存并发送免费 ARP（Gratuitous ARP）刷新对端映射。

## 主要 API

- `nx_ip_link_status_change_notify_set()`
- `nx_ip_status_check()`
- `nx_ip_driver_direct_command()`（真实 WCH ETH 驱动下执行 `WCH_NETX_POLL`）
- `nx_arp_dynamic_entries_invalidate()` / `nx_arp_gratuitous_send()`

## 依赖组件

- ThreadX
- NetX Duo

## 必要配置宏

- `NX_IP_PERIODIC_RATE`
- `WCH_NETX` 或 `WCH_NETX_USE_RAM_DRIVER`

## 硬件要求

- 带片上 ETH 的开发板（CH32V307VC、CH32V317WC、CH32H417QEU6）可通过实际插拔网线观察 `link DOWN` 与 `link UP` 恢复日志。
- RAM 驱动模式下链路启动后即保持连通状态。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-link --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/IP/LinkStatusRecovery
cmake --build build/examples/nx-link

cmake --preset dual-release -DWCH_EXAMPLE=NetX/IP/LinkStatusRecovery
cmake --build --preset dual-release
```

## 预期运行结果

- 启动后记录初始 `link UP (#1)` 并成功发送免费 ARP。
- 实板拔下网线后输出 `link DOWN (#1)`；重新插入网线后输出 `link UP (#2)` 并再次刷新 ARP。

## 注意事项

- 链路变化回调运行在 IP 线程或驱动上下文中，回调内仅应更新标志位或发送事件，不可直接调用可能阻塞的网络 API。
