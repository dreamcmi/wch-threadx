<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX 自定义 HID 双向收发示例说明。 -->

# USBX 自定义 HID 双向收发（`USBX/Device/HidCustom`）

## 示例功能

基于 Vendor Usage Page（`0xFF00`）实现免驱自定义 HID 设备：通过 Interrupt OUT（`0x01`）接收主机下发的 32 字节 Output 报告，立即经 Interrupt IN（`0x82`）原样回显；同时支持控制管道 `SET_REPORT` / `GET_REPORT` 读写 32 字节 Feature 报告。

## 主要 API

- `ux_device_stack_class_register()`（注册 `ux_device_class_hid_entry`）
- `ux_device_class_hid_read()`（同步接收 Interrupt OUT 报告）
- `ux_device_class_hid_event_set()`（异步入队发送 Interrupt IN 报告）

## 依赖组件

- ThreadX
- USBX（Device Core + HID 类）

## 必要配置宏

- `UX_DEVICE_SIDE_ONLY`
- `UX_DEVICE_ENDPOINT_BUFFER_OWNER=0`
- `UX_DEVICE_CLASS_HID_INTERRUPT_OUT_SUPPORT`（由 `cmake/usbx.cmake` 自动定义）

## 硬件要求

- **CH32V317WCU6**：P4 高速 USBHS 或 P6 全速 USBFS
- **CH32H417QEU6**：P1 全速 USBFS 或 P2 高速 USBHS

## 初始化及运行方法

```powershell
# CH32V317 USBHS
cmake -G Ninja -B build/examples/ux-hid-cust-v317 --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v317wcu6 -DWCH_USBX_PORT=HS -DWCH_EXAMPLE=USBX/Device/HidCustom
cmake --build build/examples/ux-hid-cust-v317

# CH32H417 USBFS
cmake --preset dual-usbx-fs -B build/examples/ux-hid-cust-h417 -DWCH_EXAMPLE=USBX/Device/HidCustom
cmake --build build/examples/ux-hid-cust-h417 --target v3f
```

## 预期运行结果

1. 主机免驱枚举为 `WCH USBX HID Custom`（VID `0x1A86`、PID `0xFE12`）。
2. 使用 `hidapi` / Python `hid` 库向设备写入 32 字节报告（Windows 下首字节为 Report ID `0x00`），随后读取可收到完全一致的 32 字节回显。
3. 板端日志记录回显序号、长度与首字节，`example_count` 随每帧回显递增。

## 注意事项

- H417 P1 实板已核对三组 32 字节双向回显。控制端点的 Feature 报告尚未单独验证。

- 为同时兼容 WCH USBFS（OUT 端点仅接受 64 B 最大包长）和 USBX 默认 HID 事件缓冲（32 B），本例将 EP1 OUT 设为 64 B、EP2 IN 设为 32 B；主机写入 32 B 报告时以短包形式触发 `ux_device_class_hid_read()` 立即返回。
