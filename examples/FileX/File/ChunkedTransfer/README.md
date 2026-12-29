<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 大文件分块写入、读回与 CRC 校验示例说明。 -->

# FileX 分块流式传输与 CRC 校验（`FileX/File/ChunkedTransfer`）

## 示例功能

演示在有限 RAM（仅 256 B 传输缓冲）下流式写入 4096 B（跨 8 个 512 B 扇区）的二进制文件，再故意使用与扇区大小不整除的 192 B 分块读回，覆盖跨扇区边界读写与尾块短读场景，并通过逐字节与流式 IEEE CRC-32 双重校验数据完整性。

## 主要 API

- `fx_file_write()` / `fx_file_read()`
- `fx_ex_crc32_update()`

## 依赖组件

- ThreadX、FileX

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/fx-chunked --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/File/ChunkedTransfer
cmake --build build/examples/fx-chunked
```

## 预期结果

- 日志打印写入 4096 B 的 CRC-32 与 192 B 非对齐分块读回的 CRC-32 完全一致，输出 `PASS: ChunkedTransfer verified`。

## 注意事项

- 若在真实块设备上追求最高吞吐量，读写分块长度建议与扇区/簇大小对齐（如 512 B 或其整数倍），以减少扇区读-改-写开销。
