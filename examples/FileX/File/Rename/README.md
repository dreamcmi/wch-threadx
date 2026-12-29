<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 文件重命名示例说明。 -->

# FileX 文件重命名与移动（`FileX/File/Rename`）

## 示例功能

演示 `fx_file_rename()` 的两种常见用法：同目录重命名（`DRAFT.TXT` → `FINAL.TXT`）与跨目录移动（`FINAL.TXT` → `/ARCHIVE/SAVED.TXT`），并验证旧路径返回 `FX_NOT_FOUND`、新路径内容完整无损。

## 主要 API

- `fx_file_rename()`
- `fx_directory_create()`
- `fx_file_open()` / `fx_file_read()`

## 依赖组件

- ThreadX、FileX

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/fx-rename --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/File/Rename
cmake --build build/examples/fx-rename
```

## 预期结果

- 日志打印 `renamed DRAFT.TXT -> FINAL.TXT`、`moved to /ARCHIVE/SAVED.TXT, content='rename-persistence-payload-2026'` 与 `PASS: Rename and move verified`。

## 注意事项

- 调用 `fx_file_rename()` 前必须确保源文件未被打开；若目标路径已存在同名条目将返回 `FX_ALREADY_CREATED`。
