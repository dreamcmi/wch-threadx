<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo TFTP Server 示例说明。 -->

# NetX Duo TFTP Server（`NetX/TFTP/Server`）

## 示例功能

演示在 MCU 上启动 NetX Duo TFTP Server（UDP 69 端口）并挂载静态 FileX RAM Disk：自动预置 `boot.txt` 供客户端下载，同时支持外部 TFTP 客户端上传新文件并周期汇报读写请求与字节数统计。

## 主要 API

- `fx_system_initialize()` / `fx_media_format()` / `fx_media_open()`
- `nx_tftp_server_create()` / `nx_tftp_server_start()`

## 依赖组件

- ThreadX
- FileX（官方 `_fx_ram_driver`）
- NetX Duo + `tftp` Addon

## 必要配置宏

- `NX_IP_PERIODIC_RATE`
- `FX_INCLUDE_USER_DEFINE_FILE`

## 硬件要求

- **真实 ETH + FileX RAM Disk + TFTP Server** 需 ≥ 64 KiB SRAM，推荐使用 **CH32H417**；32 KiB 单核芯片可改用 `-DWCH_NETX_DRIVER=RAM` 离线编译演练。
- 实板接入局域网（`192.168.41.7/24`）后，主机可执行 `tftp -i 192.168.41.7 GET boot.txt` 或 `tftp -i 192.168.41.7 PUT sample.txt` 验证读写。

## 初始化及运行方法

```powershell
# 推荐：CH32H417 实板 ETH
cmake --preset dual-release -DWCH_EXAMPLE=NetX/TFTP/Server
cmake --build --preset dual-release

# 可选：32 KiB 单核芯片 RAM 虚拟驱动离线构建
cmake -G Ninja -B build/examples/nx-tftp-srv --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_NETX_DRIVER=RAM -DWCH_EXAMPLE=NetX/TFTP/Server
cmake --build build/examples/nx-tftp-srv
```

### 双板直连

与[本仓客户端](../Client/README.md)直连时，两块板都要使用 ETH 驱动。客户端保持默认地址 `192.168.41.7`。仅服务端在独立目录构建时将 `NX_EX_LOCAL_IP` 设为 `192.168.41.8`，避免两块板使用同一地址。

```powershell
cmake --preset dual-release -B build/examples/nx-tftp-peer -DWCH_NETX_DRIVER=ETH -DWCH_EXAMPLE=NetX/TFTP/Server "-DCMAKE_C_FLAGS=-DNX_EX_LOCAL_IP=0xC0A82908UL"
cmake --build build/examples/nx-tftp-peer --target single_v5f
```

下方启动日志使用默认配置。双板配置中服务端地址显示为 `192.168.41.8`。

## 预期运行结果

- 启动后日志输出 `TFTP server listening on 192.168.41.7:69 (preset file: boot.txt)`。
- 收到客户端读写请求后 `rd` / `wr` / `tx` / `rx` 统计持续更新。

## 注意事项

- TFTP 主包池单包负载须满足 `NX_TFTP_PACKET_SIZE`（至少约 560 字节），本仓默认配置已满足要求。
