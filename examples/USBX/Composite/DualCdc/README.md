<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX 双路 CDC ACM 复合设备示例说明。 -->

# USBX 复合设备：双路 CDC ACM 虚拟串口（`USBX/Composite/DualCdc`）

## 示例功能

通过两个 IAD（Interface Association Descriptor）在单个 USB 物理口上同时暴露两路独立的 CDC ACM 虚拟串口（`CDC Port 0` 占接口 0/1，`CDC Port 1` 占接口 2/3），采用零拷贝批量 DMA 与双线程架构并行回显两路串口数据。

## 主要 API

- `UX_EX_IAD_DESC()`（分别声明两段 2 接口 CDC 功能组）
- `ux_device_stack_class_register()`（同一配置 1 下分别在接口 0 与接口 2 注册两份 `ux_device_class_cdc_acm_entry` 实例）
- `ux_device_class_cdc_acm_read()` / `ux_device_class_cdc_acm_write()`

## 依赖组件

- ThreadX
- USBX（Device Core + CDC ACM 类）

## 必要配置宏

[构建脚本](../../../../cmake/usbx.cmake)和 [ux_user.h](../../../../configs/ux_user.h) 共同设置以下宏。

- `UX_MAX_SLAVE_CLASS_DRIVER=3`、`UX_MAX_SLAVE_INTERFACES=4`、`UX_MAX_DEVICE_INTERFACES=4`、`UX_MAX_DEVICE_ENDPOINTS=6`
- `UX_DEVICE_ENDPOINT_BUFFER_OWNER=1`、`UX_DEVICE_CLASS_CDC_ACM_ZERO_COPY`、`UX_DEVICE_CLASS_CDC_ACM_TRANSMISSION_DISABLE`
- `UX_DEVICE_CLASS_CDC_ACM_WRITE_AUTO_ZLP` 在两路整包回显后自动补发零长度包，结束主机的变长读请求。

## 硬件要求与 DCD 端点说明

本示例共使用 6 个非零端点（`0x01`/`0x82`/`0x83` 与 `0x04`/`0x85`/`0x86`）：
- 使用 **CH32V317WCU6 USBHS（P4）** 或 **CH32H417QEU6 USBHS（P2）**，驱动须同时开放 EP1 OUT 和 EP4 OUT。
- **WCH USBFS** 只开放 EP1 至 EP3，不能运行这个复合设备。

H417 P2 和 P3 共用 PB8/PB9。先拔掉 P2，通过 P3 烧录与回读。断开 P3 后再接 P2，复位后等待 5 秒。

两路各自使用一个 512 字节 DMA 缓冲区，按实际协商速率每次接收一个最大包长（全速 64 B、高速 512 B）。短包按实际长度回显，满包不需要等待下一个包或空闲超时。

## 初始化及运行方法

```powershell
# CH32V317 USBHS
cmake --preset single-usbx-v317 -B build/examples/ux-dualcdc-v317 -DWCH_EXAMPLE=USBX/Composite/DualCdc
cmake --build build/examples/ux-dualcdc-v317

# CH32H417 P2 高速，V3F 单核
cmake --preset dual-usbx-hs -B build/examples/ux-dualcdc-h417 -DWCH_EXAMPLE=USBX/Composite/DualCdc
cmake --build build/examples/ux-dualcdc-h417 --target v3f
```

## 预期运行结果

H417 P2 已验证两路并发和分别回显，主机按端口逐字节比对，覆盖 511、512、513 字节和跨包传输。V317 P4 仅做构建验证。

1. 主机识别两个独立的虚拟串口（如 `COMx` 与 `COMy`，或 `/dev/ttyACM0` 与 `/dev/ttyACM1`）。
2. 同时打开两个端口，分别使用不同内容测试 63、64、65、511、512、513、1024 字节。每次发完等回显，无需另发换行符。两路数据应与各自发送内容逐字节一致。
3. 单独停止一路收发时，另一路仍可正常回显。`example_count` 统计两路累计回显总字节数。
