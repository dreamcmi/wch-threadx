<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief LevelX WCH 真实 NOR 硬件驱动适配示例说明。 -->

# LevelX WCH 真实 NOR 硬件驱动适配（`LevelX/NOR/DriverAdapter`）

## 示例功能

不依赖 FileX，直接展示本仓库的三层存储解耦架构在真实硬件上的使用方式：

1. **板级/芯片驱动层**（`storage.h` 中的 `wch_board_nor`）：提供 `init`/`read`/`program`/`erase` 同步接口；
2. **LevelX 通用适配层**（`ports/levelx/lx_wch_nor.h` -> `wch_lx_open()` / `wch_lx_mark()`）：将虚拟地址映射回物理分区偏移、保留首块存卷标识并校验空白状态；
3. **应用逻辑层**调用 `lx_nor_flash_sector_read()` 和 `lx_nor_flash_sector_write()` 在逻辑扇区 `0` 中保存记录，复位后读取并递增 `boot_count`。

## 主要 API

- `wch_lx_open()` / `wch_lx_mark()`
- `lx_nor_flash_sector_read()` / `lx_nor_flash_sector_write()` / `lx_nor_flash_close()`

## 依赖组件

- ThreadX、LevelX（NOR）、`ports/levelx/lx_wch_nor.c` 与对应板级 `storage.c`

## 硬件要求

- `ch32h417qeu6` 仅支持 V5F 单核纯 M 态和 `INTERNAL`。先确认并备份[独立的第 112～119 页](../../../../boards/dual/README.md#片内-flash-存储分区)。
- `ch32v307rct6` 纯 M 态可选 `INTERNAL` 或 `SPI`。两者各自与 FileX 示例使用[同一物理分区](../../README.md#真实-nor-分区)。先核对接线、备份和分区用途。已有 FAT12 卷时，本例会在校验旧记录时停机，不能直接切换使用。

## 构建与运行

```powershell
# CH32H417QEU6 内部 Flash，使用 v5f_pair.bin
cmake --preset dual-release -B build/examples/lx-nor-h417 -DWCH_TARGET=ch32h417qeu6 -DWCH_EXAMPLE=LevelX/NOR/DriverAdapter -DWCH_LEVELX_MEDIA=INTERNAL
cmake --build build/examples/lx-nor-h417 --target single_v5f

# CH32V307RCT6
# 片内 NOR Flash
cmake -G Ninja -B build/examples/lx-nor-hw-int --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=LevelX/NOR/DriverAdapter -DWCH_LEVELX_MEDIA=INTERNAL
cmake --build build/examples/lx-nor-hw-int

# SPI W25Q16 NOR Flash
cmake -G Ninja -B build/examples/lx-nor-hw-spi --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=LevelX/NOR/DriverAdapter -DWCH_LEVELX_MEDIA=SPI
cmake --build build/examples/lx-nor-hw-spi
```

## 预期结果

- 首次在空白分区运行打印 `fresh=1`、`stamped fresh WCH LevelX NOR volume signature`、`boot_count=1`；
- 直接复位后打印 `fresh=0`、`prev boot_count=1`、`boot_count=2`，并输出 `PASS: WCH NOR DriverAdapter verified`。
- 源地 V307RC 的两种介质与 H417 的 960 KiB 片内布局均已验证复位后计数递增。独立检查分区快照时，要根据 LevelX 当前有效映射定位扇区 0，再校验 12 字节记录和余下 500 字节的 `0xFF`。旧映射处仍可能保留历史计数。

## 注意事项

- 验证计数时，等 `PASS` 后直接复位，不重新烧录。换固件前必须备份并校验完整数据分区。烧录异常后，重试前先停核并另存当前分区，保留原备份。若原有卷显示 `fresh=1`，请暂停后续操作并核对备份。H417 详见[复位与重新烧录](../../../../boards/dual/README.md#复位与重新烧录)。
- 新构建目录必须明确选择板型支持的介质。请使用独立空白分区，不与 FileX 共用。共享的 LevelX 卷标识只识别分区布局，不能证明扇区 0 属于本示例。
- 已有卷在打开和读取期间禁止底层编程及擦除。只有扇区 0 的标识、校验和、保留区均符合原记录且计数未满时才允许更新。遇到 FileX 卷、读错、需修复的映射或损坏记录会停机并保留原内容。
