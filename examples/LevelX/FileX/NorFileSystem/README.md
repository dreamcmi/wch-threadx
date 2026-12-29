<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX + LevelX NOR 联合文件系统示例说明。 -->

# FileX + LevelX NOR 联合文件系统（`LevelX/FileX/NorFileSystem`）

## 示例功能

展示 FileX FAT12 文件系统与 LevelX NOR 磨损均衡层的端到端集成，通过编译宏 `WCH_LEVELX_HW` 自动适配两种后端：

- **通用模式（`-DWCH_LEVELX_MEDIA=RAM`，默认）**：在紧凑 RAM 模拟 NOR 上格式化并挂载 FileX，写入 `LX_NOR.TXT`、卸载两层并免格式化重开校验；
- **真实硬件模式**通过 `ports/levelx/fx_wch_nor.h` 挂载 CH32H417QEU6、CH32V307RCT6 片内 Flash 或 CH32V307RCT6 板载 W25Q16 SPI Flash。预设 `single-levelx-v307-internal` 和 `single-levelx-v307-spi` 分别选用 V307RC 片内与外部介质。历史别名 `-DWCH_EXAMPLE=levelx` 只选择示例，介质由 `WCH_LEVELX_MEDIA` 决定。

## 主要 API

- 硬件模式：`wch_nor_mount()` / `wch_nor_unmount()`
- 模拟模式：`lx_nor_flash_open_extended()` / `fx_ex_lx_nor_sim_driver()` / `fx_media_format()` / `fx_media_open()`
- 文件操作：`fx_file_create()` / `fx_file_seek()` / `fx_file_write()` / `fx_file_read()`

## 依赖组件

- ThreadX、FileX、LevelX（NOR）

## 硬件要求

- `WCH_LEVELX_MEDIA=RAM` 无外设要求，已在源地 V307RC 的 32 KiB RAM 配置及 H417 V5F 单核上运行。
- `WCH_LEVELX_MEDIA=INTERNAL` 支持 `ch32h417qeu6` 的 V5F 单核纯 M 态。先核对并备份[第 104～111 页](../../../../boards/dual/README.md#片内-flash-存储分区)。
- `ch32v307rct6` 纯 M 态可用 `INTERNAL` 或 `SPI`，见[物理分区](../../../FileX/Storage/NorFlash/README.md#硬件要求)。

## 构建与运行

```powershell
# 1. CH32V307RC 真实片内 NOR 预设
cmake --preset single-levelx-v307-internal
cmake --build --preset single-levelx-v307-internal

# 2. CH32V307RC 真实 SPI W25Q16 预设
cmake --preset single-levelx-v307-spi
cmake --build --preset single-levelx-v307-spi

# 3. H417 纯 M 态内部 Flash
cmake --preset dual-release -B build/examples/lx-fx-h417 -DWCH_TARGET=ch32h417qeu6 -DWCH_EXAMPLE=LevelX/FileX/NorFileSystem -DWCH_LEVELX_MEDIA=INTERNAL
cmake --build build/examples/lx-fx-h417 --target single_v5f

# 4. H417 通用 RAM 模拟 NOR
cmake --preset dual-release -B build/examples/lx-fx-ram -DWCH_EXAMPLE=LevelX/FileX/NorFileSystem -DWCH_LEVELX_MEDIA=RAM
cmake --build build/examples/lx-fx-ram --target single_v5f
```

## 预期结果

两种模式在首次写入和重挂载后都核对文件长度及全部 50 字节，重挂载成功时打印 `[remount] verified LX_NOR.TXT`。已在[真实 NOR 分区](../../README.md#真实-nor-分区)所列三种介质上完成重挂载，V307RC 的两种介质均另行核对过同卷 `BOOTCNT.BIN` 仍可读取且 CRC-32 正确。

- 硬件模式打印 `[HW_NOR] verified LX_NOR.TXT` 与 `PASS: FileX + LevelX HW NOR verified`；
- 模拟模式打印 `[RAM_SIM_NOR]` 首次写入校验、卸载后免格式化重开校验及 `PASS: FileX + LevelX RAM NOR verified`。

## 注意事项

- 示例在同一次运行中卸载并重挂载。验证复位保留时应直接复位，跨下载保留需另行核对。使用真实 NOR 时，换固件前必须备份并校验完整分区。烧录异常后，重试前先停核并另存当前分区，保留原备份。H417 详见[复位与重新烧录](../../../../boards/dual/README.md#复位与重新烧录)。
- 硬件模式仅在专用空白分区首次建卷。已有 `LX_NOR.TXT` 须与本例载荷逐字节相同才允许更新，同名文件不匹配或无法读取时会停机。不要与直接读写扇区的示例共用卷。
- 联合卸载时**必须先关闭 FileX 介质（`fx_media_close`）再关闭 LevelX（`lx_nor_flash_close`）**，确保 FileX 最终刷新请求能正常写回底层 Flash。
