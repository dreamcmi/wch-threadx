<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief LevelX NOR 初始化、打开、关闭与格式化示例说明。 -->

# LevelX NOR 初始化与格式化（`LevelX/NOR/InitFormat`）

## 示例功能

基于紧凑 RAM 模拟 NOR 后端，演示 LevelX NOR 的完整初始化生命周期：

1. 调用 `lx_nor_flash_initialize()` 初始化全局打开链表；
2. 对全 `0xFF` 空白 NOR 首次调用 `lx_nor_flash_open_extended()`，自动写入初始块头与擦除计数（`diagnostic_initial_format == 1`）；
3. `lx_nor_flash_close()` 后免擦除重新打开，验证识别已有格式（`diagnostic_initial_format == 0`）；
4. 调用 `lx_nor_flash_format()` 擦除全部非空块并重建全新 NOR 卷。

## 主要 API

- `lx_nor_flash_initialize()`
- `lx_nor_flash_open_extended()`
- `lx_nor_flash_format()`
- `lx_nor_flash_close()`

## 依赖组件

- ThreadX、LevelX（NOR）

## 硬件要求

无需外部 NOR 芯片（软件模拟后端），已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/lx-nor-init --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=LevelX/NOR/InitFormat
cmake --build build/examples/lx-nor-init
```

## 预期结果

- 日志依次输出首次打开块/扇区几何信息、免格式化重开结果、显式格式化后擦除计数，以及 `PASS: NOR InitFormat verified`。

## 注意事项

- LevelX NOR 每个物理块会保留至少 1 个 512 B 元数据扇区用于存放擦除计数、空闲位图与逻辑-物理映射表。
