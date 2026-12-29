<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief LevelX NAND 初始化、读写与释放示例说明。 -->

# LevelX NAND 初始化与扇区读写释放（`LevelX/NAND/InitReadWriteRelease`）

> **软件模拟说明**：本示例底层使用 `examples/LevelX/common/lx_example_common.c` 的紧凑 RAM 模拟 NAND 后端，不依赖真实 NAND 硬件。

## 示例功能

演示 LevelX NAND 的基本使用流程：

1. 调用 `lx_nand_flash_initialize()`、`lx_nand_flash_format_extended()` 与 `lx_nand_flash_open_extended()`；
2. 写入逻辑扇区 `0~3` 并校验；
3. 覆写逻辑扇区 `1`（V2），释放逻辑扇区 `2`（验证读取已释放扇区返回全 `0xFF` 与 `LX_SUCCESS`）；
4. 关闭后免格式化重新打开，校验扇区 `1` 与 `3` 持久保持。

## 主要 API

- `lx_nand_flash_initialize()`
- `lx_nand_flash_format_extended()` / `lx_nand_flash_open_extended()` / `lx_nand_flash_close()`
- `lx_nand_flash_sector_write()` / `lx_nand_flash_sector_read()` / `lx_nand_flash_sector_release()`

## 依赖组件

- ThreadX、LevelX（NAND）

## 硬件要求

无需外部 NAND 芯片，建议目标 RAM ≥ 32 KiB（32 KiB 目标采用 12 块 × 8 页 × 128 B；> 32 KiB 目标采用 12 块 × 8 页 × 512 B）。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/lx-nand-rw --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=LevelX/NAND/InitReadWriteRelease
cmake --build build/examples/lx-nand-rw
```

## 预期结果

- 日志输出模拟 NAND 几何参数、扇区 0~3 写入校验、扇区 2 释放后读出全 `0xFF` 及 `PASS: NAND InitReadWriteRelease verified`。

## 注意事项

- 与 LevelX NOR 读取未写扇区返回 `LX_SECTOR_NOT_FOUND` 不同，LevelX NAND 读取未写或已释放逻辑扇区会向输出缓冲填充全 `0xFF` 并返回 `LX_SUCCESS`。
