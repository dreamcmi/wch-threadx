<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX HID Mouse 鼠标设备示例说明。 -->

# USBX HID 鼠标设备（`USBX/Device/HidMouse`）

## 示例功能

将开发板枚举为标准 USB HID 3 键带滚轮鼠标设备，周期通过 Interrupt IN 端点发送相对位移报告，使主机屏幕光标以小幅方形轨迹（右 → 下 → 左 → 上）循环移动，且按键位始终为 0 以免误点击。

## 主要 API

- `ux_device_stack_class_register()`（注册 `ux_device_class_hid_entry`）
- `ux_device_class_hid_event_set()`

## 依赖组件

- ThreadX
- USBX（Device Core + HID 类）

## 必要配置宏

- `UX_DEVICE_SIDE_ONLY`
- `UX_DEVICE_ENDPOINT_BUFFER_OWNER=0`

## 硬件要求

- **CH32V317WCU6**：P4 高速 USBHS 或 P6 全速 USBFS
- **CH32H417QEU6**：P1 全速 USBFS 或 P2 高速 USBHS

## 初始化及运行方法

```powershell
# CH32V317 USBHS
cmake -G Ninja -B build/examples/ux-hid-ms-v317 --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v317wcu6 -DWCH_USBX_PORT=HS -DWCH_EXAMPLE=USBX/Device/HidMouse
cmake --build build/examples/ux-hid-ms-v317

# CH32H417 USBFS
cmake --preset dual-usbx-fs -B build/examples/ux-hid-ms-h417 -DWCH_EXAMPLE=USBX/Device/HidMouse
cmake --build build/examples/ux-hid-ms-h417 --target v3f
```

## 预期运行结果

1. 主机免驱识别为 `WCH USBX HID Mouse`。
2. 设备约每 250 ms 发送一份 4 字节报告，依次向右、下、左、上移动，每步为单轴 12 个逻辑单位。连续 4 步净位移应为零，按键和滚轮值均为零。
3. 板端每完成 1 圈记录累计报告数，`example_count` 随每次成功上报递增。

## 注意事项

- H417 P1 全速实测已在主机核对连续 24 份报告，6 圈净位移为零。主机可能从任意一步开始采样。请按设备 `1A86:FE11` 的相对位移报告核对，屏幕像素还受指针加速和边界影响。
- 端点最大包长为 8 字节。接入后会自动移动光标，测试时避免同时拖动窗口或使用其他指针设备。
