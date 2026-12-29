<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX WinUSB 自定义批量设备类示例说明。 -->

# USBX WinUSB 自定义批量回显（`USBX/Device/WinUsbBulk`）

## 示例功能

实现自定义 Vendor-Specific（`0xFF`）批量传输设备类，结合 Microsoft OS 1.0 扩展描述符（`0xEE` 字符串 + WCID `"WINUSB"` + 接口 GUID `{F7ADB823-FFAC-4625-A5EA-28D0368F363A}`），实现 Windows 端免 INF 自动绑定 WinUSB，并以双线程零拷贝 DMA 方式在 EP1 OUT / EP2 IN 间高速并行回显数据。

## 主要 API

- `ux_device_stack_microsoft_extension_register()`（注册 Microsoft OS 1.0 厂商请求回调）
- `ux_device_stack_class_register()`（注册自定义 `winusb_class_entry`）
- `ux_device_stack_transfer_request()` / `ux_device_stack_transfer_abort()`

## 依赖组件

- ThreadX
- USBX（Device Core）

## 必要配置宏

- `UX_DEVICE_SIDE_ONLY`、`UX_DEVICE_ENDPOINT_BUFFER_OWNER=1`
- `WCH_USBX_WINUSB` 由 [CMake](../../../../cmake/usbx.cmake) 定义，`WCH_USBX_BULK` 由 [ux_user.h](../../../../configs/ux_user.h) 定义。
- `WCH_USBHS_DMA`（CH32H417 V5F 高速构建将 DMA 块置于 `.usb_dma`）

## 硬件要求

- **CH32V317WCU6**：P4 高速 USBHS 或 P6 全速 USBFS
- **CH32H417QEU6**：P2 高速 USBHS 或 P1 全速 USBFS。P2 与调试口共用 PB8/PB9，使用前先断开板端 LinkE 接线，接入 USB 数据线后等待 5 秒调试窗口结束。

## 初始化及运行方法

```powershell
# CH32V317 高速 WinUSB
cmake --preset single-usbx-v317-winusb
cmake --build --preset single-usbx-v317-winusb

# CH32H417 高速 WinUSB
cmake --preset dual-usbx-hs-winusb
cmake --build --preset dual-usbx-hs-winusb

# CH32H417 全速 WinUSB
cmake --preset dual-usbx-fs-winusb
cmake --build --preset dual-usbx-fs-winusb
```

## 预期运行结果

1. 启动日志 `USBX WinUSB Bulk ready` 表示控制器已就绪。未接主机时接收线程阻塞等待，稍后接入也能枚举。主机配置完成后输出 `WinUSB Bulk activated`。
2. Windows 主机加载 WinUSB 驱动并注册接口 GUID `{F7ADB823-FFAC-4625-A5EA-28D0368F363A}`，Linux / macOS 可通过 `libusb` / `pyusb` 打开 VID `0x1A86` / PID `0xFE0C`。
3. 向批量 OUT 端点 `0x01` 分别写入 63、64、65 B（全速）或 511、512、513 B（高速），逐次从批量 IN 端点 `0x82` 按写入长度读回并比较。整包和短包均应逐字节一致，`example_count` 按成功写回的字节数累计。重新枚举后需重新打开设备，旧会话的排队数据会丢弃。

## 注意事项

- H417 P1 已在 Windows 上核对全速批量回显。该例与 [CdcAcmEcho](../CdcAcmEcho/README.md) 共用 VID/PID，主机须按 WinUSB 接口 GUID 选设备。使用 P2 时先拔掉 P2，通过 P3 烧录与回读，断开 P3 后再接 P2 并复位。

- 短包和满块立即交付，未满块的整包由 H417 的 TIM6 空闲检测或 V317 的 2 个节拍读超时交付。
- WinUSB 发送请求令 `slave_length == host_length`，整包末尾不追加零长度包（ZLP）。如果主机请求的读取长度超过整包回显长度，读取可能一直等待。大块数据宜并行提交读写，避免写满设备缓冲后双方相互等待。
