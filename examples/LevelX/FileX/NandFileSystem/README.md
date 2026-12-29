<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX + LevelX NAND 联合文件系统示例说明。 -->

# FileX + LevelX NAND 联合文件系统（`LevelX/FileX/NandFileSystem`）

> **软件模拟说明**：本示例底层使用 `examples/LevelX/common/lx_example_common.c` 的紧凑 RAM 模拟 NAND 后端（含 256B 软件 ECC），不依赖真实 NAND 硬件。

## 示例功能

完整演示 FileX 与 LevelX NAND 联合协作的关键路径，尤其是 `fx_media_driver_free_sector_update = FX_TRUE` 带来的跨层扇区回收通知：

1. 格式化并打开 LevelX NAND 与 FileX FAT12；
2. 创建并写入 `CFG.INI` 与临时文件 `TEMP.DAT`；
3. 删除占一个簇的 `TEMP.DAT`，确认可用空间恰好增加一页，且 LevelX 的 `lx_nand_flash_diagnostic_sector_release_requests` 增加一次。释放请求与日后的整块擦除分开计数；
4. 按“先 FileX 后 LevelX”顺序卸载，再免格式化重开两层，校验 `TEMP.DAT` 不复存在而 `CFG.INI` 完整无损。

## 主要 API

- `lx_nand_flash_format_extended()` / `lx_nand_flash_open_extended()` / `lx_nand_flash_close()`
- `fx_ex_lx_nand_sim_driver()`（含 `FX_DRIVER_RELEASE_SECTORS` 处理）
- `fx_file_create()` / `fx_file_write()` / `fx_file_delete()` / `fx_file_read()`

## 依赖组件

- ThreadX、FileX、LevelX（NAND）

## 硬件要求

无需外部 NAND 芯片。源地 `ch32v307rct6` 和 `ch32h417qeu6` 均已验证 RAM 模型上的单页释放和重新挂载，两个目标的[模拟页大小](../../common/lx_example_common.h)分别为 128 B 和 512 B。

## 构建与运行

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/lx-fx-nand --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=LevelX/FileX/NandFileSystem
cmake --build build/examples/lx-fx-nand

# CH32H417QEU6，V3F 引导、V5F 单核
cmake --preset dual-release -B build/examples/lx-fx-nand-h417 -DWCH_EXAMPLE=LevelX/FileX/NandFileSystem
cmake --build build/examples/lx-fx-nand-h417 --target single_v5f
```

## 预期结果

- 日志打印删除 `TEMP.DAT` 后剩余字节数增加及 `lx_releases` 计数、重挂载后校验 `CFG.INI` 一致，以及 `PASS: FileX + LevelX NAND verified`。

## 注意事项

- 在 FileX 驱动的 `FX_DRIVER_INIT` 中开启 `media_ptr->fx_media_driver_free_sector_update = FX_TRUE` 是 LevelX 磨损均衡效率的关键配置，可避免 LevelX 在垃圾回收时反复搬移已被文件系统删除的无效数据。
