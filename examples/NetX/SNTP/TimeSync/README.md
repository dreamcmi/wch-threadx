<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo SNTP 单播时间同步示例说明。 -->

# NetX Duo SNTP 时间同步（`NetX/SNTP/TimeSync`）

## 示例功能

示例向 `192.168.41.8:123` 发送单播 SNTP 请求。每次收到有效应答时，回调保存校准后的 NTP 时间和当前 ThreadX 节拍。应用线程用此后的节拍差推算当前 Unix UTC 时间，按秒和微秒打印。

## 主要 API

- `nx_sntp_client_create()` / `nx_sntp_client_set_time_update_notify()`
- `nx_sntp_client_initialize_unicast()` / `nx_sntp_client_set_local_time()`
- `nx_sntp_client_run_unicast()`
- `nx_sntp_client_receiving_updates()`
- `tx_time_get()` / `nx_sntp_client_utility_fraction_to_usecs()`

## 依赖组件

- ThreadX
- NetX Duo + `sntp` Addon

## 必要配置宏

- `NX_SNTP_CLIENT_THREAD_PRIORITY` / `NX_SNTP_CLIENT_THREAD_STACK_SIZE` / `NX_SNTP_CLIENT_UNICAST_POLL_INTERVAL`（`cmake/netx-addons.cmake` 自动配置）

## 硬件要求

- 在主机 `192.168.41.8` 启动 NTP/SNTP 服务（UDP 123 端口），或通过编译宏 `-DSNTP_DEMO_SERVER_IP=...` 指向局域网内可用 NTP 服务器。

## 初始化及运行方法

```powershell
cmake -G Ninja -B build/examples/nx-sntp --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307vct6 -DWCH_EXAMPLE=NetX/SNTP/TimeSync
cmake --build build/examples/nx-sntp

cmake --preset dual-release -DWCH_EXAMPLE=NetX/SNTP/TimeSync
cmake --build --preset dual-release
```

## 预期运行结果

- 首次同步前或同步失效后显示 `synced=0 waiting for SNTP sync`。
- 收到有效应答后，日志显示 `synced=1 updates=1 unix_utc=<当前UTC秒>.<微秒>`。相邻日志约相隔 2 秒，即使 `updates` 不变，时间也应相应推进。每次重新校准后 `updates` 增加，后续时间从新的校准值开始计算。

## 注意事项

- NTP 时间戳以 1900-01-01 为起点，换算为 Unix UTC（1970-01-01）需减去 `2208988800UL`（`0x83AA7E80`）。
- 当前版本的 `nx_sntp_client_get_local_time()` 返回最近一次校准值。示例在每次打印时用无符号节拍差处理计数器回绕，避免逐次累加舍入误差。默认 1 kHz 节拍下，时间推进的分辨率是 1 ms。
