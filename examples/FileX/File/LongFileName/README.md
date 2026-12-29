<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 长文件名与短名转换示例说明。 -->

# FileX 长文件名与 8.3 短名转换（`FileX/File/LongFileName`）

## 示例功能

演示 FAT 长文件名（VFAT LFN）的创建、打开读写，以及通过 `fx_directory_short_name_get_extended()` 与 `fx_directory_long_name_get_extended()` 在长文件名和 8.3 短名之间双向映射，最后通过短名打开同一文件校验内容一致。

## 主要 API

- `fx_file_create()` / `fx_file_open()`
- `fx_directory_short_name_get_extended()`
- `fx_directory_long_name_get_extended()`

## 依赖组件

- ThreadX、FileX

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/fx-lfn --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/File/LongFileName
cmake --build build/examples/fx-lfn
```

## 预期结果

- 日志打印创建的 LFN、自动生成的 8.3 短名（如 `WCH_TH~1.LOG`）、反查还原的完整 LFN、经短名读回的内容与 `PASS: LongFileName verified`。

## 注意事项

- 每条 LFN 额外占用多个 32 字节 FAT 目录项（每项存 13 个 UTF-16 字符），规划根目录容量时须预留足够目录项。
- 推荐使用带缓冲区长度参数的 `*_extended()` 接口，防止短/长名缓冲区越界。
