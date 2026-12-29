<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 系统时钟与文件时间戳示例说明。 -->

# FileX 系统日期时间与文件时间戳（`FileX/File/Timestamp`）

## 示例功能

演示如何通过 `fx_system_date_set()` / `fx_system_time_set()` 同步 FileX 内部软件时钟（工程中通常由 RTC 或 SNTP 提供），验证新建文件自动继承系统时间，并通过 `fx_file_date_time_set()` 显式修改文件修改时间后回读校验。

## 主要 API

- `fx_system_date_set()` / `fx_system_date_get()`
- `fx_system_time_set()` / `fx_system_time_get()`
- `fx_file_date_time_set()`
- `fx_directory_information_get()`

## 依赖组件

- ThreadX、FileX

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/fx-timestamp --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/File/Timestamp
cmake --build build/examples/fx-timestamp
```

## 预期结果

- 日志打印 `system clock=2026-03-15 14:30:20`、`auto stamp=2026-03-15 14:30:20`、`custom stamp=2026-12-28 09:45:36` 及 `PASS: Timestamp verified`。

## 注意事项

- FAT 规范使用 5 位存储秒字段（步进 2 秒），奇数秒写入后读回会向下取偶。
- 年份范围为 1980~2107，超范围将返回 `FX_INVALID_YEAR`。
