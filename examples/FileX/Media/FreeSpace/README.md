<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 剩余空间查询示例说明。 -->

# FileX 剩余空间查询（`FileX/Media/FreeSpace`）

## 示例功能

演示通过 `fx_media_space_available()`（32 位）与 `fx_media_extended_space_available()`（64 位，适用于 > 4 GiB 大容量介质）查询卷可用空间，并验证写入 1024 B 文件后剩余空间精确减少 2 个簇、删除文件后完全归还。

## 主要 API

- `fx_media_space_available()`
- `fx_media_extended_space_available()`
- `fx_file_create()` / `fx_file_write()` / `fx_file_delete()`

## 依赖组件

- ThreadX、FileX

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/fx-free-space --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/Media/FreeSpace
cmake --build build/examples/fx-free-space
```

## 预期结果

- 初始剩余 6144 B（12 簇），写入 1024 B 后剩余 5120 B（差值 1024 B），删除文件后恢复至 6144 B。
- 日志打印 `PASS: FreeSpace accounting verified`。

## 注意事项

- FAT 空间按簇粒度分配，若写入字节数不是簇大小的整数倍，实际消耗的剩余空间会向上取整到整簇。
