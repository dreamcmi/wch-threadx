<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 目录创建、重命名与删除示例说明。 -->

# FileX 目录创建、重命名与删除（`FileX/Directory/CreateDeleteRename`）

## 示例功能

演示目录的基本增删改查：创建多级目录 `/LOGS/2026`、用 `fx_directory_name_test()` 验证目录存在、验证非空目录调用 `fx_directory_delete()` 返回 `FX_DIR_NOT_EMPTY`、用 `fx_directory_rename()` 重命名为 `/LOGS/ARCH`，最后清空内部文件并逐级删除空目录。

## 主要 API

- `fx_directory_create()`
- `fx_directory_name_test()`
- `fx_directory_rename()`
- `fx_directory_delete()`

## 依赖组件

- ThreadX、FileX

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/fx-dir-crud --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/Directory/CreateDeleteRename
cmake --build build/examples/fx-dir-crud
```

## 预期结果

- 日志打印目录创建、非空拒绝 `FX_DIR_NOT_EMPTY`、目录改名成功与 `PASS: Directory CreateDeleteRename verified`。

## 注意事项

- `fx_directory_create()` 不会自动递归创建不存在的父目录，须逐级创建。
