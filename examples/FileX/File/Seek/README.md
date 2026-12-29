<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 文件绝对定位与相对定位示例说明。 -->

# FileX 绝对定位与相对定位（`FileX/File/Seek`）

## 示例功能

演示 `fx_file_seek()` 随机覆写文件中间字节，并依次验证 `fx_file_relative_seek()` 的全部四个参考基准：`FX_SEEK_BEGIN`、`FX_SEEK_FORWARD`、`FX_SEEK_BACK` 与 `FX_SEEK_END`。

## 主要 API

- `fx_file_seek()`
- `fx_file_relative_seek()`
- `fx_file_write()` / `fx_file_read()`

## 依赖组件

- ThreadX、FileX

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/fx-seek --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/File/Seek
cmake --build build/examples/fx-seek
```

## 预期结果

- 依次输出 `SEEK_BEGIN+10 -> '1234'`、`SEEK_FORWARD+2 -> 'QRST'`、`SEEK_BACK+12 -> 'IJ12'`、`SEEK_END+4 -> 'WXYZ'` 与 `PASS: Seek & relative seek verified`。

## 注意事项

- 在 FileX 中，`FX_SEEK_END` 的 `byte_offset` 为无符号偏移量，语义是“从文件末尾向前（向文件头）回退 `byte_offset` 字节”，而非带符号负数。
