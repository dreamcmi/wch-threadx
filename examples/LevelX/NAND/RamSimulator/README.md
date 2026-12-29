<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief LevelX NAND RAM 模拟器驱动接口适配详解说明。 -->

# LevelX NAND RAM 模拟器驱动接口详解（`LevelX/NAND/RamSimulator`）

> **软件模拟说明**：本示例通过紧凑 RAM 模拟 NAND 后端完整剖析 LevelX 6.5.2 NAND 驱动的适配契约，而非真实外部 NAND 驱动。

## 示例功能

详尽展示编写自定义 LevelX NAND 驱动（如 SPI NAND / FSMC 并行 NAND）必须配置的各项参数与回调：

- **几何参数**：`total_blocks`、`pages_per_block`（须 ≥ 8 以容纳元数据重建）、`bytes_per_page`；
- **Spare/OOB 区布局**：`spare_data1`（4 B 页类型与逻辑扇区号）、`spare_data2`（2 B 元数据块号）、坏块标志位（`spare[0]`）与 256B ECC 区；
- **静态工作内存切分**：映射表、擦除计数表、块状态表与双页缓冲占用明细；
- **批量接口验证**：调用 `lx_nand_flash_sectors_write()` / `read()` / `release()` 验证 `pages_read` / `pages_write` / `pages_copy` 回调链路。

## 主要 API

- `lx_ex_nand_sim_driver_init()`
- `lx_nand_flash_sectors_write()` / `lx_nand_flash_sectors_read()` / `lx_nand_flash_sectors_release()`

## 依赖组件

- ThreadX、LevelX（NAND）

## 硬件要求

无需外部 NAND 芯片，建议目标 RAM ≥ 32 KiB。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/lx-nand-sim --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=LevelX/NAND/RamSimulator
cmake --build build/examples/lx-nand-sim
```

## 预期结果

- 日志打印几何信息、OOB 分段布局、工作内存切分大小、批量读写统计及 `PASS: NAND RamSimulator contract verified`。

## 注意事项

- LevelX 6.5.2 要求新版 NAND 驱动**必须**同时提供 `lx_nand_flash_driver_pages_read`、`lx_nand_flash_driver_pages_write` 和 `lx_nand_flash_driver_pages_copy` 三个批量页回调，否则 `format` / `open` 将直接返回 `LX_ERROR`。
