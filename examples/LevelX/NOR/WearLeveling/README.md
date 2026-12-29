<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief LevelX NOR 磨损均衡验证示例说明。 -->

# LevelX NOR 磨损均衡验证（`LevelX/NOR/WearLeveling`）

## 示例功能

先向扇区 `1` 写入一份固定的冷数据，再连续改写热点扇区 `0`。每轮写入次数等于所有块的数据扇区数之和，运行 `LX_NOR_FLASH_MAX_ERASE_COUNT_DELTA + 3` 轮。默认共 7 轮，32 KiB RAM 档写入 84 次，H417 写入 294 次。逐块统计模拟器实际执行的擦除次数，核对总数、各块参与情况及最大与最小擦除次数差，并读回冷热数据。

## 主要 API

- `lx_nor_flash_sector_write()` / `lx_nor_flash_sector_read()`
- `LX_NOR_FLASH::lx_nor_flash_minimum_erase_count` / `lx_nor_flash_maximum_erase_count`

## 依赖组件

- ThreadX、LevelX（NOR）

## 硬件要求

无需外部 NOR 芯片（软件模拟后端），已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/lx-nor-wl --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=LevelX/NOR/WearLeveling
cmake --build build/examples/lx-nor-wl
```

## 预期结果

- 日志逐块打印 `physical block N: erase_count=...`，可见全部物理块均参与了擦写且 `delta <= 6`，冷数据扇区 `1` 内容完整无损，最终输出 `PASS: NOR WearLeveling verified`。

## 注意事项

- 当空闲扇区足够时，擦除次数等于最小值加 `LX_NOR_FLASH_MAX_ERASE_COUNT_DELTA`（默认 `4`）的块仍可优先回收。因此预留首次填充、跨过阈值及后续回收各一轮，给冷数据所在块留出迁移机会。
