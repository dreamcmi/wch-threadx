<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX CDC ACM + HID 复合设备示例说明。 -->

# USBX 复合设备：CDC ACM + HID（`USBX/Composite/CdcHid`）

## 示例功能

在单个 USB 设备内同时暴露两个功能类，由双应用线程并行提供服务：
- **接口 0 / 1（经 IAD 绑定）**：CDC ACM 虚拟串口（EP1 OUT / EP2 IN / EP3 Notify IN），实时回显串口字节流。
- **接口 2**：Vendor HID 遥测设备（EP4 Interrupt IN），每 1 秒异步上报包含 HID 帧序号与 CDC 累计字节数的 8 字节 Input 报告。

## 主要 API

- `UX_EX_IAD_DESC()`（Interface Association Descriptor）
- `ux_device_stack_class_register()`（同一配置内分别向接口 0 注册 `cdc_acm`、向接口 2 注册 `hid`）
- `ux_device_class_cdc_acm_read()` / `ux_device_class_cdc_acm_write()`
- `ux_device_class_hid_event_set()`

## 依赖组件

- ThreadX
- USBX（Device Core + CDC ACM 类 + HID 类）

## 必要配置宏

由 `cmake/usbx.cmake` 在复合设备模式下自动定义：
- `UX_MAX_SLAVE_CLASS_DRIVER=3`、`UX_MAX_SLAVE_INTERFACES=4`、`UX_MAX_DEVICE_INTERFACES=4`、`UX_MAX_DEVICE_ENDPOINTS=6`
- `UX_DEVICE_ENDPOINT_BUFFER_OWNER=0`
- `UX_DEVICE_CLASS_CDC_ACM_WRITE_AUTO_ZLP` 让 CDC 的整包回显以零长度包结束，主机无需等下一次发送。

## 硬件要求

- **必须选择 USBHS 控制器**。本例使用 4 个非零端点 `0x01`/`0x82`/`0x83`/`0x84`，仅 EP1 为 OUT。
  - **CH32V317WCU6**：P4 USBHS（`-DWCH_USBX_PORT=HS`）
  - **CH32H417QEU6**：P2 USBHS（`dual-usbx-hs`）
- USBFS 仅开放 EP1～EP3，CMake 拒绝全速控制器配置。H417 P2 与 P3 共用 PB8/PB9，先拔掉 P2，通过 P3 烧录与回读。断开 P3 后再接 P2，复位后等待 5 秒。

## 初始化及运行方法

```powershell
# CH32V317 USBHS
cmake -G Ninja -B build/examples/ux-cdchid-v317 --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v317wcu6 -DWCH_USBX_PORT=HS -DWCH_EXAMPLE=USBX/Composite/CdcHid
cmake --build build/examples/ux-cdchid-v317

# CH32H417 USBHS
cmake --preset dual-usbx-composite
cmake --build --preset dual-usbx-composite --target v3f
```

## 预期运行结果

H417 P2 已在高速连接下逐笔核对 CDC 回显与 HID 累计字节增量，包括 512 B 的整数倍，均不需追加短包。本次主机交互验证使用 V3F 镜像。

1. 主机同时枚举出 1 个虚拟串口设备与 1 个自定义 HID 设备（`WCH USBX CDC+HID`）。
2. 向虚拟串口发送数据可收到原样回显；同时用 `hidapi` 读取 HID Input 报告，可见低 4 字节为递增心跳序号、高 4 字节为 CDC 累计回显字节数。
3. CDC 按实际协商的端点包长逐包读取，高速为 512 字节，全速为 64 字节。可分别发送 511、512、513、1024 字节，每笔等回显完整后再发下一笔。整包也应独立完成，HID 只累计有效数据字节。

## 注意事项

- 复合设备描述符的设备类三元组固定为 `bDeviceClass=0xEF, bDeviceSubClass=0x02, bDeviceProtocol=0x01`，使 Windows/Linux/macOS 通用复合父驱动按 IAD 正确拆分子功能。
