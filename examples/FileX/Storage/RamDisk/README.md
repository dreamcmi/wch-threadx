<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX RAM Disk 完整持久化周期示例说明。 -->

# FileX RAM Disk 完整示例（`FileX/Storage/RamDisk`）

## 示例功能

基于上游 `_fx_ram_driver` 完整演示内存虚拟磁盘的建卷、文本与二进制文件写入、卸载、校验 FAT 引导签名 `0x55AA`，以及免格式化重挂载后的完整内容与 CRC-32 回读校验。本例也是历史别名 `-DWCH_EXAMPLE=filex` 的默认目标。

## 主要 API

- `fx_media_format()` / `fx_media_open()` / `fx_media_close()`
- `fx_file_create()` / `fx_file_open()` / `fx_file_write()` / `fx_file_read()`

## 依赖组件

- ThreadX、FileX

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
# 单核预设（兼容别名 filex）
cmake --preset single-filex-v317
cmake --build --preset single-filex-v317

# 或直接指定示例路径
cmake -G Ninja -B build/examples/fx-ramdisk --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/Storage/RamDisk
cmake --build build/examples/fx-ramdisk
```

## 预期结果

- 日志打印引导签名 `0x55aa`、重挂载读回的 `INFO.TXT`、`DATA.BIN` CRC-32 一致及 `PASS: RamDisk full persistence cycle verified`。

## 注意事项

- RAM Disk 断电后数据丢失，适用于教学验证、临时文件缓存或网络服务测试；需要掉电持久化请参考 `FileX/Storage/NorFlash` 或 `LevelX/FileX/NorFileSystem`。
