<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 文件大小查询与属性读写示例说明。 -->

# FileX 文件大小与属性管理（`FileX/File/SizeAttributes`）

## 示例功能

演示如何查询文件字节大小及读写 FAT 文件属性位（`FX_READ_ONLY`、`FX_HIDDEN`、`FX_ARCHIVE`），并验证：

- 设置 `FX_READ_ONLY` 后，以 `FX_OPEN_FOR_WRITE` 打开返回 `FX_ACCESS_ERROR`，而 `FX_OPEN_FOR_READ` 保持正常；
- 清除 `FX_READ_ONLY` 后恢复追加写入，文件大小相应增长。

## 主要 API

- `fx_directory_information_get()`
- `fx_file_attributes_read()`
- `fx_file_attributes_set()`

## 依赖组件

- ThreadX、FileX

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/fx-attr --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/File/SizeAttributes
cmake --build build/examples/fx-attr
```

## 预期结果

- 日志打印初始大小与属性、加锁属性 `0x23`、只读拦截成功、解锁追加后的新大小及 `PASS: SizeAttributes verified`。

## 注意事项

- 修改属性时不得传入 `FX_DIRECTORY` 或 `FX_VOLUME`，否则将返回 `FX_INVALID_ATTR`。
