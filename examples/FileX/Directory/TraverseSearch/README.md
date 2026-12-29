<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 目录遍历与文件搜索示例说明。 -->

# FileX 目录遍历与文件搜索（`FileX/Directory/TraverseSearch`）

## 示例功能

演示在 `/SCAN` 子目录中创建混合的目录、短名文件与长名文件，使用 `fx_directory_first_full_entry_find()` 与 `fx_directory_next_full_entry_find()` 顺序遍历所有条目直至返回 `FX_NO_MORE_ENTRIES`，打印每个条目的类型、字节大小与修改时间戳，并按 `.BIN` 后缀完成大小写不敏感搜索统计。

## 主要 API

- `fx_directory_default_set()`
- `fx_directory_first_full_entry_find()`
- `fx_directory_next_full_entry_find()`

## 依赖组件

- ThreadX、FileX

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/fx-traverse --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/Directory/TraverseSearch
cmake --build build/examples/fx-traverse
```

## 预期结果

- 日志列出 `[DIR ] SUBDIR` 及 3 个文件，标注 `BOOT.BIN` 与 `sensor_firmware_v2.bin` 为 `[MATCH .BIN]`，输出 `summary: dirs=1 files=3 bin_matches=2` 与 `PASS: TraverseSearch verified`。

## 注意事项

- 接收名称的缓冲区须至少为 `FX_MAX_LONG_NAME_LEN`（256 B）并建议静态分配，避免占满线程栈。
- 子目录遍历会返回 `.` 与 `..` 特殊条目，统计有效业务条目时应显式过滤。
