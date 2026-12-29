<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 真实 WCH NOR Flash 持久化示例说明。 -->

# FileX 真实 WCH NOR Flash 持久化（`FileX/Storage/NorFlash`）

## 示例功能

通过 `ports/levelx/fx_wch_nor.h` 在真实 NOR 上挂载 FAT12 文件系统，持久化并递增 `BOOTCNT.BIN` 启动计数。底层使用 LevelX NOR 管理擦写，硬件分区和回调由板级代码选择。

## 主要 API

- `wch_nor_mount()` / `wch_nor_unmount()`
- `lx_nor_flash_initialize()`
- `fx_file_open()` / `fx_file_read()` / `fx_file_write()` / `fx_media_flush()`

## 依赖组件

- ThreadX、FileX、LevelX（NOR）、`ports/levelx/fx_wch_nor.c`、`ports/levelx/lx_wch_nor.c` 与对应板级 `storage.c`

## 硬件要求

- `ch32h417qeu6` 仅支持 V5F 单核纯 M 态和 `INTERNAL`。先确认并备份[第 104～111 页](../../../../boards/dual/README.md#片内-flash-存储分区)，与 `LevelX/FileX/NorFileSystem` 共用此卷。
- `ch32v307rct6` 纯 M 态支持两种介质。
  - `-DWCH_LEVELX_MEDIA=INTERNAL` 只适用于 288 KiB Flash、32 KiB RAM 布局。示例链接区为前 128 KiB，数据区为 `0x08040000` 起的 32 KiB。
  - `-DWCH_LEVELX_MEDIA=SPI` 使用 [SPI1 接线](../../../../boards/single/ch32v307/README.md)的 W25Q16（JEDEC `EF 40 15`），数据区为 `0x0F0000` 起的 64 KiB。

源地 V307RC 的两种介质和 H417 的 960 KiB 片内布局均已验证正常复位后的计数与 CRC-32。首次烧录前先核对[真实 NOR 分区](../../../LevelX/README.md#真实-nor-分区)。V307RC 的标准镜像会占用原程序入口。

## 构建与运行

```powershell
# CH32H417QEU6 内部 Flash，使用 v5f_pair.bin
cmake --preset dual-release -B build/examples/fx-nor-h417 -DWCH_TARGET=ch32h417qeu6 -DWCH_EXAMPLE=FileX/Storage/NorFlash -DWCH_LEVELX_MEDIA=INTERNAL
cmake --build build/examples/fx-nor-h417 --target single_v5f

# CH32V307RCT6
# 片内 NOR Flash
cmake -G Ninja -B build/examples/fx-nor-int --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/Storage/NorFlash -DWCH_LEVELX_MEDIA=INTERNAL
cmake --build build/examples/fx-nor-int

# 外部 SPI NOR Flash（W25Q16）
cmake -G Ninja -B build/examples/fx-nor-spi --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/Storage/NorFlash -DWCH_LEVELX_MEDIA=SPI
cmake --build build/examples/fx-nor-spi
```

## 预期结果

- 首次在全空白分区上电时自动建立 FAT12 卷并登记卷标识，`boot_count=1`；
- 等本轮写入和卸载完成后直接复位，`boot_count` 持续递增（2、3、…）并通过 CRC-32 校验。
- 日志输出 `PASS: WCH hardware NOR FileX verified`。

## 注意事项

- 验证计数时，等 `PASS` 后直接复位，不重新烧录。换固件前必须备份并校验完整数据分区。烧录异常后，重试前先停核并另存当前分区，保留原备份。H417 的两个分区都要核对，见[复位与重新烧录](../../../../boards/dual/README.md#复位与重新烧录)。
- 新构建目录必须明确选择板型支持的介质。首次建卷只允许全空白专用分区，无法识别的非空分区会被拒绝。不要与直接操作扇区的 `LevelX/NOR/DriverAdapter` 共用分区。
- 只有打开文件返回 `FX_NOT_FOUND` 时才创建记录。已有文件出现读错、长度不符、标识或 CRC-32 错误、计数已满时会停机，保留原文件。此例的单文件写入未提供断电恢复。
