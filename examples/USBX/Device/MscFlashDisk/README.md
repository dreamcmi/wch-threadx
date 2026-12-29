<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX MSC Flash Disk 块存储分层示例说明。 -->

# USBX MSC Flash 磁盘（`USBX/Device/MscFlashDisk`）

## 示例功能

演示如何将 USBX MSC 协议回调与底层物理块存储驱动解耦：通过 `ux_msc_flash_ops_t` 接口抽象扇区读写、4 KiB 块擦除与同步，默认内置一个严格遵循 NOR Flash 物理特性的 4 KiB 擦除块 RAM 模拟器（初始全 `0xFF`，仅允许 `1 → 0` 编程，`0 → 1` 翻转必须先整块读-改-擦-写），并预置 FAT12 卷与 `FLASH.TXT`。

## 主要 API

- `ux_msc_flash_ops_t`（`init` / `read_sectors` / `write_sectors` / `erase_block` / `sync`）
- `ux_device_stack_class_register()`（注册 `ux_device_class_storage_entry`）
- `UX_SLAVE_CLASS_STORAGE_PARAMETER` / `UX_SLAVE_CLASS_STORAGE_LUN`

## 依赖组件

- ThreadX
- USBX（Device Core + Mass Storage 类）

## 必要配置宏

- `UX_DEVICE_SIDE_ONLY`
- `UX_DEVICE_ENDPOINT_BUFFER_OWNER=0`

## 硬件要求

- **推荐 USBFS 全速口**：CH32V317 P6（`-DWCH_USBX_PORT=FS`）或 CH32H417 P1（`dual-usbx-fs`）。
- 模拟器默认容量：CH32V317 为 2 × 4 KiB = 8 KiB（16 扇区），CH32H417 为 8 × 4 KiB = 32 KiB（64 扇区）。

## 如何接入真实 SPI NOR / QSPI Flash

**默认示例仅使用 RAM。** [初始化线程](example.c)每次启动都会调用 `flash_disk_format_fat12()` 写入引导扇区、FAT、根目录和示例文件。接真实介质前先备份并确认独立分区，去掉启动时自动格式化的步骤。只有明确确认空白且允许初始化的分区才可建卷。

1. `init()`：初始化 SPI/QSPI 外设并读 JEDEC ID 校验 Flash 型号。
2. `erase_block(block_index)`：发送 Write Enable (`0x06`) + Sector Erase 4 KiB (`0x20`) 并轮询 WIP 位。
3. `read_sectors()` / `write_sectors()`：将逻辑 512 B 扇区映射至物理 4 KiB 块（必要时配合 LevelX 磨损均衡，或通过 4 KiB 缓存执行 RMW）。
4. 参考 [SPI NOR 协议层](../../../../ports/storage/spi_nor.c) 和 [LevelX 适配层](../../../../ports/levelx/README.md) 实现 `g_flash_ops`。不要让主机和开发板文件系统同时写同一个卷。

## 初始化及运行方法

```powershell
# CH32V317 USBFS（推荐）
cmake -G Ninja -B build/examples/ux-msc-fl-v317 --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v317wcu6 -DWCH_USBX_PORT=FS -DWCH_EXAMPLE=USBX/Device/MscFlashDisk
cmake --build build/examples/ux-msc-fl-v317

# CH32H417 USBFS（推荐）
cmake --preset dual-usbx-fs -B build/examples/ux-msc-fl-h417 -DWCH_EXAMPLE=USBX/Device/MscFlashDisk
cmake --build build/examples/ux-msc-fl-h417 --target v3f
```

## 预期运行结果

1. 主机识别到名为 `WCH FLASHDK` 的磁盘，根目录可见 `FLASH.TXT`。
2. 仅当写入需把某一位从 0 改为 1 时，模拟器才执行 4 KiB 读改擦写并递增 `total_erases`。板端每 2 秒记录累计 I/O 扇区数与模拟擦除次数。
3. H417 P1 已验证主机读取 `FLASH.TXT` 的 81 字节内容，未单独验证主机写入或真实 NOR 擦写。

## 注意事项

- MSC 命令接收与 [MscRamDisk](../MscRamDisk/README.md#注意事项) 共用一套适配，接收容量随全速或高速协商结果调整。
- 若希望将片上/外置 NOR Flash 暴露为长期频繁写入的 U 盘，生产环境建议在 `write_sectors()` 下层引入 LevelX 做磨损均衡。
