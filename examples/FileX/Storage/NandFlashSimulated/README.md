<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 挂载 LevelX NAND RAM 模拟器示例说明。 -->

# FileX + LevelX NAND RAM 模拟器（`FileX/Storage/NandFlashSimulated`）

> **软件模拟说明**：本示例底层使用 `examples/LevelX/common/lx_example_common.c` 中的**紧凑 RAM 模拟 NAND Flash 驱动**（含真实 1→0 编程约束、块擦除、坏块标记及 256B 软件 ECC），**并非真实外部 SPI/并行 NAND 芯片驱动**，掉电后 RAM 内容会丢失。

## 示例功能

演示在无需真实 NAND 硬件的前提下，将 FileX 完整运行于 LevelX NAND 磨损均衡层之上：

1. 调用 `lx_nand_flash_format_extended()` 与 `lx_nand_flash_open_extended()` 初始化并打开模拟 NAND；
2. 通过 `fx_ex_lx_nand_sim_driver` 格式化并打开 FileX FAT12 卷；
3. 创建写入 `NAND.TXT`，依次关闭 FileX 与 LevelX NAND；
4. 免格式化重开 LevelX NAND 与 FileX，读回比对内容并打印底层模拟 NAND 页读/写/擦除与 ECC 统计。

## 主要 API

- `lx_nand_flash_initialize()` / `lx_nand_flash_format_extended()` / `lx_nand_flash_open_extended()` / `lx_nand_flash_close()`
- `fx_media_format()` / `fx_media_open()` / `fx_media_close()`
- `fx_ex_lx_nand_sim_driver()`

## 依赖组件

- ThreadX、FileX、LevelX（NAND）、`examples/LevelX/common/lx_example_common.c`

## 硬件要求

无需外部 NAND 芯片。源地 `ch32v307rct6` 的 32 KiB RAM 配置采用 12 块 × 8 页 × 128 B，`ch32h417qeu6` 采用 12 块 × 8 页 × 512 B。两种 RAM 模型均已上板验证重挂载后读回 `NAND.TXT`。

## 构建与运行

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/fx-nand-sim --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/Storage/NandFlashSimulated
cmake --build build/examples/fx-nand-sim

# CH32H417QEU6，V3F 引导、V5F 单核
cmake --preset dual-release -B build/examples/fx-nand-sim-h417 -DWCH_EXAMPLE=FileX/Storage/NandFlashSimulated
cmake --build build/examples/fx-nand-sim-h417 --target single_v5f
```

## 预期结果

- 日志打印 `[SIM]` 几何参数、写入卸载、重挂载读回内容及底层页读写/擦除统计，最终输出 `PASS: NandFlashSimulated verified`。

## 迁移至真实硬件 NAND 说明

迁移至真实 NAND 时须重新核对页大小、块数、Spare/OOB 布局与 ECC 要求，实现底层读写、擦除与坏块管理回调。先替换示例每次启动都执行的格式化流程，避免覆盖现有数据。
