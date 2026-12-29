<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 文件创建与删除示例说明。 -->

# FileX 文件创建与删除（`FileX/File/CreateDelete`）

## 示例功能

演示 `fx_file_create()` 与 `fx_file_delete()` 的正常路径及常见边界返回值：

- 创建空文件 `REPORT.TXT` 并通过 `fx_directory_information_get()` 核对初始属性与 0 字节长度；
- 校验同名重复创建返回 `FX_ALREADY_CREATED`；
- 删除文件后，校验再次删除或打开均返回 `FX_NOT_FOUND`。

## 主要 API

- `fx_file_create()`
- `fx_directory_information_get()`
- `fx_file_delete()`
- `fx_file_open()`

## 依赖组件

- ThreadX、FileX

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/fx-create-del --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/File/CreateDelete
cmake --build build/examples/fx-create-del
```

## 预期结果

- 依次输出创建成功、重复创建返回 `FX_ALREADY_CREATED`、删除后返回 `FX_NOT_FOUND` 及 `PASS: CreateDelete verified`。

## 注意事项

- 在 FileX 中，若文件正处于打开状态，`fx_file_delete()` 会返回 `FX_ACCESS_ERROR`；删除前必须先关闭所有指向该文件的 `FX_FILE` 句柄。
