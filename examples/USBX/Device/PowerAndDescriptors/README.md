<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX 电源管理与完整描述符示例说明。 -->

# USBX 电源管理与完整描述符（`USBX/Device/PowerAndDescriptors`）

## 示例功能

**H417 P1 已部分验证。** 主机已核对描述符、CDC 查询和拔插后的总线事件。空闲期间未观察到系统挂起或主机授权远程唤醒。当前 WCH DCD 未实现设备主动唤醒主机。

1. 配置 Device、Configuration、IAD 和 6 个字符串描述符。`bmAttributes = 0xE0` 声明自供电及远程唤醒能力。仅 USBHS 构建包含 Device Qualifier，USBFS 对该请求返回 STALL。
2. 通过 `ux_example_device_change_callback()` 与 `ux_example_state_set_hook()` 监听 `CONFIGURED` / `SUSPENDED` / `RESUMED` / `REMOVED` 状态变迁。
3. 当设备进入挂起态且主机使能 `DEVICE_REMOTE_WAKEUP` 时，等待 2 秒，复查状态后调用 `ux_device_stack_host_wakeup()` 并记录返回结果。当前 WCH 驱动不驱动总线唤醒信号。
4. 通过附带的 CDC ACM 虚拟串口，主机发送任意字符即可实时回传当前协商速率、供电模式与电源事件计数。

## 主要 API

- `ux_device_stack_initialize()`（注册 `change_callback` 与完整字符串/语言框架）
- `ux_device_stack_host_wakeup()`（在挂起态发起远程唤醒）
- `ux_example_state_set_hook()` / `ux_example_state_get()`

## 依赖组件

- ThreadX
- USBX（Device Core + CDC ACM 类）

## 必要配置宏

- `UX_DEVICE_SIDE_ONLY`
- `UX_DEVICE_ENDPOINT_BUFFER_OWNER=1`

## 硬件要求

- **CH32V317WCU6**：P4 USBHS 或 P6 USBFS
- **CH32H417QEU6**：P1 USBFS 或 P2 USBHS

## 初始化及运行方法

```powershell
# CH32V317 USBHS
cmake -G Ninja -B build/examples/ux-pwr-v317 --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v317wcu6 -DWCH_USBX_PORT=HS -DWCH_EXAMPLE=USBX/Device/PowerAndDescriptors
cmake --build build/examples/ux-pwr-v317

# CH32H417 USBFS
cmake --preset dual-usbx-fs -B build/examples/ux-pwr-h417 -DWCH_EXAMPLE=USBX/Device/PowerAndDescriptors
cmake --build build/examples/ux-pwr-h417 --target v3f
```

## 预期运行结果

1. 使用 `lsusb -v`（Linux）或 USBView（Windows）查看设备描述符，可见 `Self Powered`、`Remote Wakeup` 标志以及全部 6 个字符串索引（`WCH`、`WCH USBX Power Demo`、`WCHPWR0100`、`SelfPowered+RWU`、`CDC Control`、`CDC Data`）。
2. H417 P1 的配置描述符为 75 字节，含两个接口和三个非零端点，声明最大电流 100 mA。打开枚举出的虚拟串口发送任意字符。P1 首次配置后应看到 `speed=FS(12M) power=SELF`。主机未授权远程唤醒时显示 `rwu_cap=1 rwu_en=0`。记录当前 `cfg`、`susp`、`res`、`disc` 计数作为基线。
3. 保持 H417 P3 供电，只拔插 P1。重新枚举后重新打开虚拟串口，对照同一次启动内的 `cfg`、`susp` 和 `res`。实测这三项均有增长。拔插引起的总线变化不能证明主机空闲挂起或设备主动唤醒。

## 注意事项

- WCH USBFS/USBHS 驱动在控制线程中上报挂起和恢复。可让主机挂起后再恢复该端口，重新查询 `susp` 和 `res` 计数。复位会清除待处理的电源事件。
- `rwu_cap` 表示描述符声明的能力，`rwu_en` 表示主机授权。当前驱动未实现主动驱动 K 态，唤醒请求会返回 `UX_FUNCTION_NOT_SUPPORTED`。需由主机恢复通信。
- 调试采样后曾出现 CDC 查询超时和调试器重连失败，复位后恢复，原因未定位。排查时先核对设备重新枚举和当前串口，再检查板端状态。
