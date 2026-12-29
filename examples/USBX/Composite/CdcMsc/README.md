<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX CDC ACM + MSC 复合设备示例说明。 -->

# USBX 复合设备：CDC ACM + MSC U 盘（`USBX/Composite/CdcMsc`）

## 示例功能

演示在单个 USB 设备内同时运行虚拟串口（CDC ACM）与大容量内存盘（MSC RAM Disk）：
- **接口 0 / 1（经 IAD 绑定）**：CDC ACM 虚拟串口（EP1 OUT / EP2 IN / EP3 Notify IN），工作线程执行串口回显。
- **接口 2**：MSC Mass Storage 内存盘（EP4 OUT / EP5 IN），内置预格式化 FAT12 磁盘及 `README.TXT`，由 USBX 内部 Storage 线程异步响应主机 SCSI 命令。

## 主要 API

- `UX_EX_IAD_DESC()`
- `ux_device_stack_class_register()`（接口 0 注册 `cdc_acm`，接口 2 注册 `storage`）
- `ux_device_class_cdc_acm_read()` / `ux_device_class_cdc_acm_write()`
- `UX_SLAVE_CLASS_STORAGE_PARAMETER` / `UX_SLAVE_CLASS_STORAGE_LUN`

## 依赖组件

- ThreadX
- USBX（Device Core + CDC ACM 类 + Mass Storage 类）

## 必要配置宏

由 `cmake/usbx.cmake` 自动配置：
- `UX_MAX_SLAVE_CLASS_DRIVER=3`、`UX_MAX_SLAVE_INTERFACES=4`、`UX_MAX_DEVICE_INTERFACES=4`、`UX_MAX_DEVICE_ENDPOINTS=6`
- `UX_DEVICE_ENDPOINT_BUFFER_OWNER=0`
- `UX_DEVICE_CLASS_CDC_ACM_TRANSMISSION_DISABLE` 保留同步读写，省去未用的两个异步 CDC 线程和栈，使 V317 的 16 KiB USBX 池可容纳 MSC 线程与五个端点缓冲。
- `UX_DEVICE_CLASS_CDC_ACM_WRITE_AUTO_ZLP` 在回显数据恰好填满一个包时补发零长度包，结束主机的变长读请求。

## 硬件要求与 DCD 端点说明

本示例使用 5 个非零端点（`0x01`/`0x82`/`0x83`/`0x04`/`0x85`，含 2 个 OUT 端点）：
- **CH32V317WCU6 USBHS（P4）** 使用 4 KiB RAM 磁盘（8 扇区）以适配 32 KiB SRAM。
- **CH32H417QEU6 USBHS（P2）** 使用 16 KiB RAM 磁盘（32 扇区），驱动须同时开放 EP1 OUT 与 EP4 OUT。
- **WCH USBFS** 只开放 EP1 至 EP3，不能运行这个复合设备。

H417 P2 和 P3 共用 PB8/PB9。先拔掉 P2，通过 P3 烧录与回读。断开 P3 后再接 P2，复位后等待 5 秒。首次接入 Windows 时，等到串口可打开且磁盘挂载完成再收发。

CDC 按实际总线速率每次读取一个最大包长（全速 64 B、高速 512 B），短包按实际长度回显。MSC 接收 31 字节 CBW 时，`cmake/usbx.cmake` 在构建目录生成的 USBX 存储线程副本按 EP4 的最大包长申请接收空间，保留原有的实际长度检查。

## 初始化及运行方法

```powershell
# CH32V317 USBHS 编译验证
cmake --preset single-usbx-v317 -B build/examples/ux-cdcmsc-v317 -DWCH_EXAMPLE=USBX/Composite/CdcMsc
cmake --build build/examples/ux-cdcmsc-v317

# CH32H417 P2 高速，V3F 单核
cmake --preset dual-usbx-hs -B build/examples/ux-cdcmsc-h417 -DWCH_EXAMPLE=USBX/Composite/CdcMsc
cmake --build build/examples/ux-cdcmsc-h417 --target v3f
```

## 预期运行结果

H417 P2 已验证高速 CDC 回显与 RAM 盘同时工作。主机在持续回显期间写入 1,025 字节，刷新、重开并绕过文件缓存读回，内容逐字节一致。V317 P4 仅做构建验证。

1. 主机同时枚举出一个虚拟串口和一个卷标为 `WCH CDCMSC` 的可移动磁盘。
2. 依次发送 63、64、65、511、512、513、1024 字节，每次等到回显完整且与原数据一致后再发下一组，无需另发换行符。
3. 回显期间读取磁盘 `README.TXT`，另写一个小文件并回读比对。`example_count` 记录串口字节数与磁盘读写扇区数之和。RAM 磁盘中的改动在复位后清除。
