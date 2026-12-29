<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX FAT 格式化与卷标校验示例说明。 -->

# FileX FAT 格式化与卷标校验（`FileX/Media/Format`）

## 示例功能

演示调用 `fx_media_format()` 将原始 RAM Disk 格式化为 FAT12 卷，验证引导扇区中的初始卷标 `"WCH_VOL01"`，并通过 `fx_media_volume_set()` 在根目录更新卷标为 `"WCH_NEW02"` 后回读校验。

## 主要 API

- `fx_media_format()`
- `fx_media_open()`
- `fx_media_volume_get_extended()`
- `fx_media_volume_set()`
- `fx_media_close()`

## 依赖组件

- ThreadX、FileX

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/fx-format --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/Media/Format
cmake --build build/examples/fx-format
```

## 预期结果

- 日志打印 `boot volume label='WCH_VOL01' fat12=1 clusters=12` 及 `dir volume label='WCH_NEW02'`。
- 最终输出 `PASS: Format and volume label verified`。

## 注意事项

- FAT 卷标最长为 11 个 ASCII 字符（不含 `\0`）；新代码推荐使用带长度参数的 `fx_media_volume_get_extended()` 替代已弃用的 `fx_media_volume_get()`。
