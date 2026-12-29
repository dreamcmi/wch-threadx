<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo Web HTTP Server 示例说明。 -->

# NetX Duo Web HTTP Server（`NetX/HTTP/Server`）

## 示例功能

演示在嵌入式 MCU 上运行 NetX Web HTTP Server（80 端口）：自动格式化并挂载一块静态 FileX RAM Disk，预置 `index.html` 静态首页，同时通过 `request_notify` 回调拦截 `/api/status` 返回动态 JSON 响应，展示静态网页与动态接口并存的经典模式。

## 主要 API

- `fx_system_initialize()` / `fx_media_format()` / `fx_media_open()`
- `nx_web_http_server_create()` / `nx_web_http_server_start()`
- `nx_web_http_server_callback_generate_response_header()`
- `nx_web_http_server_callback_packet_send()`

## 依赖组件

- ThreadX
- FileX（官方 `_fx_ram_driver` RAM 盘）
- NetX Duo + `web` Addon

## 必要配置宏

- `NX_IP_PERIODIC_RATE`
- `FX_INCLUDE_USER_DEFINE_FILE`（构建系统自动装配 FileX）

## 硬件要求

- **真实 ETH + FileX RAM Disk + HTTP Server** 同时运行需约 40 KiB 以上 SRAM，推荐使用 **CH32H417**（`dual-netx-http` / `dual-release`）或 RAM ≥ 64 KiB 目标；32 KiB SRAM 单核芯片（如 CH32V307VC）叠加 1536 B 以太网主包池会超出 32 KiB RAM，如需在 32 KiB 芯片上离线演练可改用 `-DWCH_NETX_DRIVER=RAM`（约 31.3 KiB RAM）。
- 实板接入局域网（`192.168.41.7/24`）后，在主机浏览器或命令行访问：
  - `curl http://192.168.41.7/` 与 `curl http://192.168.41.7/index.html` 均返回同一份静态首页。GET 回调将根路径映射到 `/index.html`，交由 FileX 打开文件。
  - `curl http://192.168.41.7/api/status`（返回回调生成的 JSON）

## 初始化及运行方法

```powershell
# 推荐：CH32H417 实板 ETH
cmake --preset dual-netx-http
cmake --build --preset dual-netx-http

# 可选：32 KiB 单核芯片使用官方 RAM 虚拟驱动离线编译
cmake -G Ninja -B build/examples/nx-http-srv --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_NETX_DRIVER=RAM -DWCH_EXAMPLE=NetX/HTTP/Server
cmake --build build/examples/nx-http-srv
```

## 预期运行结果

- 启动后日志输出 `HTTP server running at http://192.168.41.7:80/`。
- 访问 `/api/status` 时日志输出 `served dynamic /api/status (#1)`，并周期统计总 GET 请求数与发送字节数。

## 注意事项

- 在 `request_notify` 回调中自行构造并发送完响应后，必须返回 `NX_WEB_HTTP_CALLBACK_COMPLETED` 告知 HTTP Server 不要重复处理该请求；若希望交给内置 FileX 静态文件服务，则返回 `NX_SUCCESS`。
