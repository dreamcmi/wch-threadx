<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo FTP Server 示例说明。 -->

# NetX Duo FTP Server（`NetX/FTP/Server`）

## 示例功能

演示在 MCU 上启动 NetX Duo FTP 服务端（21 端口）并对接 FileX RAM Disk：启动时自动格式化内存盘并写入 `readme.txt`，通过自定义登录/登出回调控制访问权限（支持 `anonymous` 或 `wch`/`threadx`），支持外部 FTP 客户端列目录、上传和下载文件。

## 主要 API

- `fx_system_initialize()` / `fx_media_format()` / `fx_media_open()`
- `nx_ftp_server_create()` / `nx_ftp_server_start()`

## 依赖组件

- ThreadX
- FileX（官方 `_fx_ram_driver`）
- NetX Duo + `ftp` Addon

## 必要配置宏

- `NX_IP_PERIODIC_RATE`
- `FX_INCLUDE_USER_DEFINE_FILE`

## 硬件要求

- **真实 ETH + FileX RAM Disk + FTP Server** 需 ≥ 64 KiB SRAM，推荐使用 **CH32H417**；32 KiB 单核芯片仅适用于 `-DWCH_NETX_DRIVER=RAM` 离线编译演练。
- 实板接入局域网（`192.168.41.7/24`）后，主机可使用 `ftp 192.168.41.7` 或 `curl -u wch:threadx ftp://192.168.41.7/readme.txt` 测试访问。

## 初始化及运行方法

```powershell
# 推荐：CH32H417 实板 ETH
cmake --preset dual-release -DWCH_EXAMPLE=NetX/FTP/Server
cmake --build --preset dual-release

# 可选：32 KiB 单核芯片 RAM 虚拟驱动离线构建
cmake -G Ninja -B build/examples/nx-ftp-srv --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_NETX_DRIVER=RAM -DWCH_EXAMPLE=NetX/FTP/Server
cmake --build build/examples/nx-ftp-srv
```

### 双板直连

与[本仓客户端](../Client/README.md)直连时，两块板都要使用 ETH 驱动。客户端保持默认地址 `192.168.41.7`。仅服务端在独立目录构建时将 `NX_EX_LOCAL_IP` 设为 `192.168.41.8`，避免两块板使用同一地址。

```powershell
cmake --preset dual-release -B build/examples/nx-ftp-peer -DWCH_NETX_DRIVER=ETH -DWCH_EXAMPLE=NetX/FTP/Server "-DCMAKE_C_FLAGS=-DNX_EX_LOCAL_IP=0xC0A82908UL"
cmake --build build/examples/nx-ftp-peer --target single_v5f
```

下方启动日志使用默认配置。双板配置中服务端地址显示为 `192.168.41.8`。

## 预期运行结果

- 启动后日志输出 `FTP server listening on 192.168.41.7:21`。
- 客户端登录并下载/上传文件时打印登录来源 IP 与累计收发字节数。

## 注意事项

- FTP 控制通道与数据通道均采用明文传输，示例中的静态测试凭据仅用于局域网教学演示。
