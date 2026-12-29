<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief LevelX NOR RAM 模拟器机制详解示例说明。 -->

# LevelX NOR RAM 模拟器机制演示（`LevelX/NOR/RamSimulator`）

> **软件模拟说明**：本示例演示的是 `examples/LevelX/common/lx_example_common.c` 中的**紧凑 RAM 模拟 NOR Flash**，用于在无硬件 Flash 环境下学习 NOR 物理特性与 LevelX 驱动适配接口。

## 示例功能

分两阶段直观展示为何 NOR Flash 需要 LevelX 中间层：

1. **物理层约束验证**：直接写模拟 NOR 存储阵列，验证 `1→0` 编程成功，而未经擦除企图将 `0` 改回 `1` 被驱动严格拦截并返回 `LX_INVALID_WRITE`；
2. **LevelX 透明抽象**：擦除后挂载 LevelX NOR，对同一逻辑扇区 0 先全写 `0x00` 再全写 `0xAA`。每次都清除写缓冲残留后读回并核对整个 512 字节扇区，同时检查底层非法写入计数为零。

## 主要 API

- `lx_ex_nor_sim_reset()` / `lx_ex_nor_sim_raw_write_word()`
- `lx_ex_nor_sim_driver_init()`
- `lx_nor_flash_open_extended()` / `lx_nor_flash_sector_write()` / `lx_nor_flash_sector_read()`

## 依赖组件

- ThreadX、LevelX（NOR）

## 硬件要求

无需外部 NOR 芯片（软件模拟后端），已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/lx-nor-sim --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=LevelX/NOR/RamSimulator
cmake --build build/examples/lx-nor-sim
```

## 预期结果

- 日志打印阶段 1 合法 `1->0` 成功、`0->1` 拦截返回 `LX_INVALID_WRITE`；阶段 2 经 LevelX 完成 `0x00->0xAA` 逻辑扇区覆写且非法写入计数为 0，最终输出 `PASS: NOR RamSimulator rules verified`。

## 注意事项

- 本例展示的 `lx_ex_nor_sim_driver_init()` 完整适配了 `LX_NOR_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE` 条件编译，可直接作为编写自定义 SPI/QSPI NOR 驱动的参考模板。
