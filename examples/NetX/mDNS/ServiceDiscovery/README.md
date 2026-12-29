<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo mDNS 服务发布与发现示例说明。 -->

# NetX Duo mDNS 服务注册与发现（`NetX/mDNS/ServiceDiscovery`）

## 示例功能

演示局域网零配置发现协议 mDNS / DNS-SD：注册本地主机名 `wch-node.local`、对外宣告 `wch-device._http._tcp.local`（端口 80，带 TXT 属性），同时开启持续查询和一次性查询（`nx_mdns_service_one_shot_query()`）发现局域网内其他 `_http._tcp` 服务。

## 主要 API

- `nx_mdns_create()` / `nx_mdns_enable()`
- `nx_mdns_service_add()`
- `nx_mdns_service_notify_set()`
- `nx_mdns_service_continuous_query()` / `nx_mdns_service_one_shot_query()`
- `nx_mdns_service_lookup()`

## 依赖组件

- ThreadX
- NetX Duo + `mdns` Addon + IGMP 组播

## 必要配置宏

- `WCH_NETX_MULTICAST` / `WCH_NETX_MDNS`（构建系统自动启用）
- `NX_IP_PERIODIC_RATE`

## 硬件要求

- 实板接入局域网后，在 PC 上可执行 `ping wch-node.local` 或 `dns-sd -B _http._tcp` / `avahi-browse -a` 观察本设备发布的名称与服务。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-mdns --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/mDNS/ServiceDiscovery
cmake --build build/examples/nx-mdns

cmake --preset dual-release -DWCH_EXAMPLE=NetX/mDNS/ServiceDiscovery -DWCH_NETX_DRIVER=ETH
cmake --build --preset dual-release
```

## 预期运行结果

- 启动后探测回调输出本地主机名与服务注册成功状态（`probe state=1/3`）。
- `one-shot` 可能命中本机 `wch-device`。示例另按索引遍历 `_http._tcp` 缓存，跳过本机和缺少名称、IPv4 或端口的记录，打印其他主机的服务名称、地址和端口。
- 默认指定对端 `NX_EX_PEER_IP` 为 `192.168.41.8`。对端宣告服务后应出现 `discovered ... (192.168.41.8:...) target=1`。若只有本机或其他主机，则继续打印 `waiting for`。这里演示的是服务缓存发现，服务在线性还需实际连接验证。

## 注意事项

- mDNS 使用 IPv4 组播地址 `224.0.0.251:5353`，必须先调用 `nx_igmp_enable()` 并确保网卡开启组播过滤（`WCH_NETX_MULTICAST`）。
- `NX_MDNS_SERVICE` 结构体较大（约 650 字节），应声明为静态变量避免占用线程栈。
