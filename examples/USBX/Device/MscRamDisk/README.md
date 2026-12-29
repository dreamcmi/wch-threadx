<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX MSC RAM Disk U 盘示例说明。 -->

# USBX MSC 内存盘（`USBX/Device/MscRamDisk`）

## 示例功能

基于 USBX 官方 Mass Storage Class（BOT / SCSI）将片上静态 SRAM 模拟为可移动 USB 磁盘（U 盘）。启动时在 LBA 0~3 写入标准 FAT12 引导扇区、FAT 表、根目录及示例文件 `README.TXT`，主机接入后无需手工格式化即可直接挂载浏览与读写。

## 主要 API

- `ux_device_stack_class_register()`（注册 `ux_device_class_storage_entry`）
- `UX_SLAVE_CLASS_STORAGE_PARAMETER` / `UX_SLAVE_CLASS_STORAGE_LUN`
- 媒体回调：`media_read`、`media_write`、`media_flush`、`media_status`

## 依赖组件

- ThreadX
- USBX（Device Core + Mass Storage 类）

## 必要配置宏

- `UX_DEVICE_SIDE_ONLY`
- `UX_DEVICE_ENDPOINT_BUFFER_OWNER=0`（由 `cmake/usbx.cmake` 自动设置）

## 硬件要求

- **推荐 USBFS 全速口**：CH32V317 P6（`-DWCH_USBX_PORT=FS`）或 CH32H417 P1（`dual-usbx-fs`）。
- 内存容量自适应：CH32V317 为 8 KiB（16 × 512 B 扇区），CH32H417 为 32 KiB（64 × 512 B 扇区）。

## 初始化及运行方法

```powershell
# CH32V317 USBFS（推荐）
cmake -G Ninja -B build/examples/ux-msc-ram-v317 --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v317wcu6 -DWCH_USBX_PORT=FS -DWCH_EXAMPLE=USBX/Device/MscRamDisk
cmake --build build/examples/ux-msc-ram-v317

# CH32H417 USBFS（推荐）
cmake --preset dual-usbx-fs -B build/examples/ux-msc-ram-h417 -DWCH_EXAMPLE=USBX/Device/MscRamDisk
cmake --build build/examples/ux-msc-ram-h417 --target v3f
```

## 预期运行结果

1. 主机识别到名为 `WCH RAMDISK` 的可移动磁盘，根目录可见 `README.TXT`。
2. 打开 `README.TXT` 可读取预置说明文本。H417 P1 实测核对了 75 字节内容，未单独验证主机写入。若要测试写入，请先确认选择的是开发板的 RAM 盘。
3. 板端每 2 秒记录累计读写扇区数，`example_count` 随扇区 I/O 递增。

## 注意事项

- 本工程按协商的包长为 MSC 命令预留 DMA 缓冲，保留 31 B 命令长度校验。详见 [USBX 端口说明](../../README.md#wch-硬件端口引脚与-dcd-边界说明)。
- 内存盘掉电不保存，断电复位后将恢复为初始 FAT12 镜像。
