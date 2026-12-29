<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief LevelX NAND 坏块管理与 ECC 纠错示例说明。 -->

# LevelX NAND 坏块管理与 256B ECC 纠错（`LevelX/NAND/BadBlockAndEcc`）

> **软件模拟说明**：本示例底层使用紧凑 RAM 模拟 NAND 后端，允许安全注入出厂坏块标记与物理页单比特翻转。

## 示例功能

分三阶段验证 NAND Flash 必备的两项可靠性机制：

1. **256B 海明 ECC 原语验证**：调用 `lx_nand_flash_256byte_ecc_compute()` 与 `lx_nand_flash_256byte_ecc_check()`，分别验证无错返回 `LX_SUCCESS`、1-bit 翻转返回 `LX_NAND_ERROR_CORRECTED` 并自动修复原数据、2-bit 翻转返回 `LX_NAND_ERROR_NOT_CORRECTED`；
2. **坏块跳过管理**：在物理块 `5` 的 `spare[0]` 写入 `LX_NAND_BAD_BLOCK`（`0x00`）。格式化后检查 `lx_nand_flash_bad_blocks == 1`。打开后检查恢复的状态表中只有块 `5` 标为坏块，验证 `erase_count[5] == 0` 且逻辑扇区映射跳过该块。
3. **读路径实时 1-bit 纠错**：向逻辑扇区 `0` 对应的物理页注入 1-bit 翻转，调用 `lx_nand_flash_sector_read()` 验证驱动透明纠错并正确递增 `lx_nand_flash_page_corrections`。

## 主要 API

- `lx_nand_flash_256byte_ecc_compute()` / `lx_nand_flash_256byte_ecc_check()`
- `lx_ex_nand_sim_mark_bad_block()` / `lx_ex_nand_sim_inject_bit_flip()`
- `lx_nand_flash_sector_write()` / `lx_nand_flash_sector_read()`

## 依赖组件

- ThreadX、LevelX（NAND）

## 硬件要求

无需外部 NAND 芯片，建议目标 RAM ≥ 32 KiB。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/lx-nand-ecc --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=LevelX/NAND/BadBlockAndEcc
cmake --build build/examples/lx-nand-ecc
```

## 预期结果

- 日志依次打印直接 ECC 计算/1-bit 纠正/2-bit 检错、物理块 5 被跳过、读路径自动修复 1-bit 翻转（`page_corrections=1`）以及 `PASS: NAND BadBlockAndEcc verified`。

## 注意事项

- LevelX 6.5.2 打开卷时会清空控制块，扫描到设备信息页即停止。此时 `lx_nand_flash_bad_blocks` 只反映扫描到的坏块，日志中的 `bad_blocks` 取自完整状态表。
- 256B 软 ECC 仅具备 1-bit 纠错与 2-bit 检错（SEC-DED）能力；现代 SLC/MLC SPI NAND 若要求 ≥ 4-bit/512B BCH ECC，应优先启用芯片片内 ECC 引擎。
