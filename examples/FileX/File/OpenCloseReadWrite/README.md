<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 文件打开、关闭与读写示例说明。 -->

# FileX 文件读写基础（`FileX/File/OpenCloseReadWrite`）

## 示例功能

演示最常用的 FileX 文件读写流程：创建 `HELLO.TXT`、以 `FX_OPEN_FOR_WRITE` 写入内容并关闭刷新、以 `FX_OPEN_FOR_READ` 读回并逐字节比对、验证读至末尾继续读取返回 `FX_END_OF_FILE`。

## 主要 API

- `fx_file_create()`
- `fx_file_open()`（`FX_OPEN_FOR_WRITE` / `FX_OPEN_FOR_READ`）
- `fx_file_write()`
- `fx_file_read()`
- `fx_file_close()`

## 依赖组件

- ThreadX、FileX

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/fx-rw --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/File/OpenCloseReadWrite
cmake --build build/examples/fx-rw
```

## 预期结果

- 日志打印写入字节数、读回字符串 `'Hello Eclipse FileX on WCH QingKe RISC-V!'` 以及 `PASS: OpenCloseReadWrite verified`。

## 注意事项

- `FX_FILE` 控制块体积约 480 B，请使用静态变量而非小线程栈局部变量分配。
