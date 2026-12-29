<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX DFU 1.1 固件升级类示例说明。 -->

# USBX DFU 1.1 固件升级（`USBX/Device/Dfu`）

## 示例功能

设备以 DFU Mode（`bInterfaceProtocol = 0x02`）枚举，通过 EP0 接收 `DFU_DNLOAD`。从块号 0 开始，按顺序每块写入 128 字节，末块可以短于 128 字节。V317 的 RAM 暂存区为 2 KiB，H417 为 8 KiB。

接收结束后，设备报告实际长度和 IEEE CRC-32。设备没有原始文件的预期值，校验由主机通过 `DFU_UPLOAD` 回读后完成。示例不写 Flash，重启后恢复内置的演示内容。

标准 DFU 接口保持 `FE/01/02`，只使用 EP0。设备同时提供 Microsoft OS 1.0 兼容 ID `WINUSB` 和独立接口 GUID `{209E1586-744C-42A3-9752-93CDDB7CB63D}`，供 Windows 匹配系统自带的 WinUSB 驱动。VID/PID 为 `1A86:FE40`，序列号为 `WCHDFU0100`。设备版本 `bcdDevice` 提至 `0x0111`，供 Windows 重新查询扩展描述符。DFU 版本仍为 `0x0110`。

## 主要 API

- `ux_device_stack_microsoft_extension_register()`（在启动控制器前注册兼容 ID 和接口 GUID）
- `ux_device_stack_class_register()`（注册 `dfu_ram_entry`，由它调用 `ux_device_class_dfu_entry`）
- `UX_SLAVE_CLASS_DFU_PARAMETER`（`read`、`write`、`get_status`、`notify` 回调）
- `ux_device_class_dfu_state_get()`

## 依赖组件

- ThreadX
- USBX（Device Core + DFU 类）

## 必要配置宏

- `UX_DEVICE_SIDE_ONLY`
- `UX_DEVICE_ENDPOINT_BUFFER_OWNER=0`
- `UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH >= 142`（扩展属性占 142 B，DFU 每块 128 B，本仓默认 256 B）

## 硬件要求

仅使用控制端点 EP0。按板型选择接口。
- **CH32V317WCU6**：P4 USBHS 或 P6 USBFS
- **CH32H417QEU6**：P1 USBFS 或 P2 USBHS

## 初始化及运行方法

```powershell
# CH32V317 USBHS
cmake -G Ninja -B build/examples/ux-dfu-v317 --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v317wcu6 -DWCH_USBX_PORT=HS -DWCH_EXAMPLE=USBX/Device/Dfu
cmake --build build/examples/ux-dfu-v317

# CH32H417 USBFS
cmake --preset dual-usbx-fs -B build/examples/ux-dfu-h417 -DWCH_EXAMPLE=USBX/Device/Dfu
cmake --build build/examples/ux-dfu-h417 --target v3f
```

Windows 首次接入时等系统安装 WinUSB 后再测试，无须为此示例提供自定义 INF。若旧版本设备已有其他绑定，请先核实设备管理器中的硬件 ID、版本和驱动。主机端可使用支持 WinUSB 的 `dfu-util` 验证。

```powershell
# 列出设备，确认 VID/PID 为 1a86:fe40，暂存区标为 /2K/128 或 /8K/128
dfu-util -l

# 下发非空原始二进制文件，大小不超过暂存区
dfu-util -d 1a86:fe40 -a 0 -D test_fw.bin
if ($LASTEXITCODE) { throw "DFU 下载失败" }

# 保持供电，不复位。回读到新文件，并与原文件逐字节比对
$readback = "readback-$([guid]::NewGuid()).bin"
dfu-util -d 1a86:fe40 -a 0 -U $readback
if ($LASTEXITCODE) { throw "DFU 回读失败" }
fc.exe /b test_fw.bin $readback
if ($LASTEXITCODE) { throw "DFU 回读文件比对失败" }
```

## 预期运行结果

H417 P1 已通过 Windows WinUSB 完成 RAM 下载和上传比对。实测 257 字节按 128、128、1 字节以及结束空包传输，回读字节和 CRC-32 均一致。上面的 `dfu-util` 命令是另一种验证方法。

1. 串口打印 `DFU download begin` 和 `DFU received <N> bytes, CRC32=0x...`。例如输入 9 个 ASCII 字节 `123456789`（无换行）时，预期 CRC-32 为 `0xcbf43926`。
2. `fc.exe /b` 返回 0，说明主机回读内容与下发文件一致。`example_count` 随读写块数递增。
3. 漏块、超出暂存区或块长超过 128 字节时，写回调返回错误并报告实际写入 0 字节。中止下载会丢弃未完成的数据。

## RAM 模式的状态切换

当前 USBX 6.5.2 在下载结束的 `GETSTATUS` 成功后默认进入 `dfuMANIFEST-WAIT-RESET`。本示例声明了 `ManifestationTolerant`，RAM 操作在结束通知中同步完成。因此示例入口仅对已接收完成、处于 `dfuMANIFEST-SYNC` 的接口 0 标准 `GETSTATUS` 请求转入 `dfuIDLE`，由 USBX 返回状态。主机可保持供电直接回读。升级 USBX 时请复核此分支，真实 Flash 升级须按写入和复位要求设计。
