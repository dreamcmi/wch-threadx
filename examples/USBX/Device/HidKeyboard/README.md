<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX HID Keyboard 键盘设备示例说明。 -->

# USBX HID 键盘设备（`USBX/Device/HidKeyboard`）

## 示例功能

将开发板枚举为标准 USB HID Boot 键盘设备，注册 63 字节键盘报告描述符。通过 Interrupt IN 周期发送 8 字节按下和释放报告，依次循环 A～Z 的键码。控制端点接收主机通过 `SET_REPORT` 下发的 LED 状态。

**连接 USB 数据线前，先让空白编辑器或专用 HID 测试窗口保持前台。** 设备配置完成后会自动输入按键。测试结束先断开设备，再切回终端或代码窗口。

## 主要 API

- `ux_device_stack_class_register()`（注册 `ux_device_class_hid_entry`）
- `ux_device_class_hid_event_set()`
- `UX_SLAVE_CLASS_HID_PARAMETER`（`callback` / `get_callback` / `set_protocol_callback`）

## 依赖组件

- ThreadX
- USBX（Device Core + HID 类）

## 必要配置宏

- `UX_DEVICE_SIDE_ONLY`
- `UX_DEVICE_ENDPOINT_BUFFER_OWNER=0`（由 `cmake/usbx.cmake` 自动设置）

## 硬件要求

- **CH32V317WCU6**：P4 高速 USBHS 或 P6 全速 USBFS
- **CH32H417QEU6**：P1 全速 USBFS 或 P2 高速 USBHS（P2 复用 PB8/PB9，启动延时 5 秒）

## 初始化及运行方法

```powershell
# CH32V317 USBHS
cmake -G Ninja -B build/examples/ux-hid-kb-v317 --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v317wcu6 -DWCH_USBX_PORT=HS -DWCH_EXAMPLE=USBX/Device/HidKeyboard
cmake --build build/examples/ux-hid-kb-v317

# CH32H417 USBFS
cmake --preset dual-usbx-fs -B build/examples/ux-hid-kb-h417 -DWCH_EXAMPLE=USBX/Device/HidKeyboard
cmake --build build/examples/ux-hid-kb-h417 --target v3f
```

## 预期运行结果

1. 主机免驱识别为标准 USB HID 键盘（`WCH USBX HID Keyboard`）。
2. 约每 2 秒按下并释放一次按键，`example_count` 随成功发送的按键组数递增。显示字符取决于主机键盘布局、大小写锁定和输入法。
3. 切换主机键盘的 Num Lock、Caps Lock、Scroll Lock 时，在板端日志检查 `host LED state` 的 bit 0、1、2。验证后恢复主机原有锁定状态。

## 注意事项

- H417 P1 全速实测已核对从 A 至 Z 再回到 A 的 27 组按下与释放报告，三种锁定键的 LED 回报均与主机操作一致。
- 固件在按下后等待约 40 ms，再发送全零释放报告。主机观察到的间隔还受 HID 轮询和系统调度影响。
