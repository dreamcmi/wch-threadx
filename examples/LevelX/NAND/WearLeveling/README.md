<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief LevelX NAND 磨损均衡示例说明。 -->

# LevelX NAND 磨损均衡验证（`LevelX/NAND/WearLeveling`）

> **软件模拟说明**　示例按块统计 RAM 模拟器执行的擦除操作。结果只反映本次工作负载下的分配与回收行为，不能推算真实 NAND 寿命。

## 示例功能

在同一逻辑块组内写入伴随扇区 `1` 后，对逻辑扇区 `0` 连续覆写 28 轮：每次块内页用尽时，LevelX NAND 自动分配新空闲物理块、通过 `pages_copy` 保留有效页、更新映射并擦除旧块加入空闲队尾轮换。最终打印全部物理块的擦除次数及相对磨损表，验证擦写被分散到多个物理块且数据完整无损。

## 主要 API

- `lx_nand_flash_sector_write()` / `lx_nand_flash_sector_read()`
- `LX_NAND_FLASH::lx_nand_flash_erase_count_table`

## 依赖组件

- ThreadX、LevelX（NAND）

## 硬件要求

无需外部 NAND 芯片，建议目标 RAM ≥ 32 KiB。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/lx-nand-wl --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=LevelX/NAND/WearLeveling
cmake --build build/examples/lx-nand-wl
```

## 预期结果

- 日志逐块打印 `physical block N: erase_count=...`，显示多个物理块共同分担擦除负载，校验扇区 `0` 与 `1` 数据完好并输出 `PASS: NAND WearLeveling verified`。

## 注意事项

- LevelX NAND 同时维护主/备元数据块链，在元数据翻页重建时也会轮换擦除元数据块，从而让数据区与元数据区共同受磨损均衡管理。
