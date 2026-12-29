<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX CDC ACM 虚拟串口回显示例说明。 -->

# USBX CDC ACM 虚拟串口回显（`USBX/Device/CdcAcmEcho`）

## 示例功能

使用 Eclipse ThreadX USBX 官方 CDC ACM 设备类枚举为标准虚拟串口（COM / `/dev/ttyACM*`），通过接收/发送双线程与 DMA 缓冲环并行回显主机发送的全部字节，并响应波特率、数据位、DTR/RTS 控制线变更回调。

## 主要 API

- `ux_system_initialize()` / `ux_device_stack_initialize()`（经 `ux_example_stack_start()` 封装）
- `ux_device_stack_class_register()`（注册 `ux_device_class_cdc_acm_entry`）
- `ux_device_class_cdc_acm_ioctl()`（设置读超时、查询线路参数与 DTR/RTS）
- `ux_device_class_cdc_acm_read()` / `ux_device_class_cdc_acm_write()`
- `ux_example_dcd_start()`（底层 WCH USBHS/USBFS 启动）

## 依赖组件

- ThreadX
- USBX（Device Core + CDC ACM 类）

## 必要配置宏

- `UX_DEVICE_SIDE_ONLY`
- `UX_DEVICE_ENDPOINT_BUFFER_OWNER=1`、`UX_DEVICE_CLASS_CDC_ACM_ZERO_COPY`、`UX_DEVICE_CLASS_CDC_ACM_TRANSMISSION_DISABLE`、`UX_DEVICE_CLASS_CDC_ACM_WRITE_AUTO_ZLP`（由 `configs/*/ux_user.h` 自动启用）
- `WCH_USBX_FS`（选择全速口时由 CMake 定义）
- `WCH_USBHS_DMA`（CH32H417 V5F 高速构建自动将缓冲放置于 `.usb_dma` 共享 SRAM）

## 硬件要求

- **CH32V317WCU6**：P4 高速 USBHS 口（`-DWCH_USBX_PORT=HS`）或 P6 全速 USBFS 口（`-DWCH_USBX_PORT=FS`）
- **CH32H417QEU6**：P2 高速 USBHS 口（`-DWCH_USBX_PORT=HS`，与 PB8/PB9 调试口复用，上电预留 5 秒调试窗口）或 P1 全速 USBFS 口（`-DWCH_USBX_PORT=FS`）

## 初始化及运行方法

```powershell
# CH32V317 高速 USBHS（P4）
cmake -G Ninja -B build/examples/ux-cdc-v317 --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v317wcu6 -DWCH_USBX_PORT=HS -DWCH_EXAMPLE=USBX/Device/CdcAcmEcho
cmake --build build/examples/ux-cdc-v317

# CH32H417 全速 USBFS（P1）
cmake --preset dual-usbx-fs -DWCH_EXAMPLE=USBX/Device/CdcAcmEcho
cmake --build --preset dual-usbx-fs

# CH32H417 高速 USBHS（P2）
cmake --preset dual-usbx-hs -DWCH_EXAMPLE=USBX/Device/CdcAcmEcho
cmake --build --preset dual-usbx-hs
```

## 预期运行结果

1. 启动日志 `USBX CDC ACM Echo ready` 表示控制器已就绪。未接主机时接收线程阻塞等待，稍后接入也能枚举。H417 P2 需先断开板端 LinkE 接线，接入 USB 数据线后等待 5 秒调试窗口结束。
2. 主机配置完成后，板端日志出现 `CDC ACM activated`。打开设备的虚拟串口（产品字符串 `WCH USBX CDC Echo`），可在板端观察主机设置的波特率和 DTR/RTS 变化。
3. 分别发送 63、64、65 B（全速）或 511、512、513 B（高速），逐次按发送长度收齐并比较回显。整包和短包均应逐字节一致，`example_count` 按成功写回的字节数累计。重新枚举后需重新打开串口，旧会话的排队数据会丢弃。

## 注意事项

- H417 P1 已验证先启动再接入主机，以及复位后重新枚举和回显。P2 与 P3 共用 PB8/PB9，烧录前断开 P2，回读后断开 P3 再接 P2 并复位。

- 示例使用演示 VID/PID（`0x1A86` / `0xFE0C`），量产产品须替换为合法申请的 VID/PID。
- CDC 按字节流回显。短包和满块立即交付，未满块的整包由 H417 的 TIM6 空闲检测或 V317 的 2 个节拍读超时交付。整包结尾由 USBX 自动补零长度包（ZLP），不计入回显字节数。
- 接收/发送线程将抢占阈值设为 3（与 WCH DCD 控制线程优先级相同），修改优先级时须同步核对阈值。
