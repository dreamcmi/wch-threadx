<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 文件末尾追加写入示例说明。 -->

# FileX 文件追加写入（`FileX/File/Append`）

## 示例功能

重点演示 FileX 与 POSIX `fopen("w")` 的一项关键差异：**在 FileX 中使用 `FX_OPEN_FOR_WRITE` 打开已有文件不会清空原内容，而是自动将文件当前位置定位到 EOF（末尾）**。本例连续三次打开 `APPEND.LOG` 并直接写入，验证内容自然拼接。

## 主要 API

- `fx_file_open(..., FX_OPEN_FOR_WRITE)`
- `fx_file_write()`
- `fx_file_read()`

## 依赖组件

- ThreadX、FileX

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/fx-append --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/File/Append
cmake --build build/examples/fx-append
```

## 预期结果

- 日志打印第 2、3 次打开时的初始偏移量均自动等于当前文件长度；
- 最终读回 `'line1:boot;line2:sensor=25C;line3:ok'` 并输出 `PASS: Append semantics verified`。

## 注意事项

- 若希望从文件开头覆写，请在 `FX_OPEN_FOR_WRITE` 打开后显式调用 `fx_file_seek(&file, 0u)` 或 `fx_file_truncate_release(&file, 0u)`。
