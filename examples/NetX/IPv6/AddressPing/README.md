<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo IPv6 地址配置、邻居发现与 ICMPv6 Ping 示例说明。 -->

# NetX Duo IPv6 地址配置与 Ping（`NetX/IPv6/AddressPing`）

## 示例功能

演示 NetX Duo IPv6 双栈启用、接口链路本地地址（`fe80::/10`）自动生成、静态 ULA 全局地址（`fd00:0041::7/64`）配置、地址回读、ICMPv6 Ping（`nxd_icmp_ping()`）以及 IPv6 邻居发现缓存（`nxd_nd_cache_hardware_address_find()`）查询。

## 主要 API

- `nxd_ipv6_enable()` / `nxd_icmp_enable()`
- `nxd_ipv6_address_set()` / `nxd_ipv6_address_get()`
- `nxd_icmp_ping()`
- `nxd_nd_cache_hardware_address_find()`

## 依赖组件

- ThreadX
- NetX Duo（IPv6 + IPv6 组播 + 网卡组播过滤）

## 必要配置宏

- 未定义 `NX_DISABLE_IPV6`（自动启用 `FEATURE_NX_IPV6`）
- `NX_ENABLE_IPV6_MULTICAST` / `NX_MAX_IPV6_ADDRESSES=5` / `NX_MAX_MULTICAST_GROUPS=12` / `WCH_NETX_MULTICAST`（构建系统为本示例自动配置）

## 硬件要求

- 真实 ETH 模式下，为主机网卡添加静态 IPv6 地址 `fd00:0041::8/64`，即可双向互 Ping `fd00:0041::7`。
- RAM 虚拟驱动模式下自动对本机 `fd00:0041::7` 执行自环 ICMPv6 Ping。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-ipv6 --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/IPv6/AddressPing
cmake --build build/examples/nx-ipv6

cmake --preset dual-release -DWCH_EXAMPLE=NetX/IPv6/AddressPing -DWCH_NETX_DRIVER=ETH
cmake --build --preset dual-release
```

## 预期运行结果

- 等待重复地址检测（DAD）完成，两项地址都能回读后，依次打印链路本地 IPv6 地址与 `fd00:0041::7/64`，随后启动 Ping。若尚未就绪，每 10 秒打印两个查询状态并继续等待。
- 每 2 秒发送一次 ICMPv6 Ping；收到应答时输出往返 RTT 与 NDP 缓存表解析出的对端 MAC 地址。

## 注意事项

- IPv6 邻居请求（NS）依赖 Solicited-Node 组播（目的 MAC 前缀 `33:33`），使用真实网卡时必须启用 `WCH_NETX_MULTICAST`（本仓构建已自动开启）。
