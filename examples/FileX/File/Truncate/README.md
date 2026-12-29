<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 文件截断与簇释放示例说明。 -->

# FileX 文件截断与簇释放（`FileX/File/Truncate`）

## 示例功能

对比 `fx_file_truncate()` 与 `fx_file_truncate_release()` 的行为差异：

- `fx_file_truncate(file, 600)` 仅缩小文件逻辑大小，**保留原已分配的 FAT 簇链**（便于后续再次扩容避免反复分配）；
- `fx_file_truncate_release(file, 300)` 缩小文件大小的同时**立刻将末尾不再需要的 3 个簇（1536 B）释放回 FAT 空闲池**。

## 主要 API

- `fx_file_truncate()`
- `fx_file_truncate_release()`
- `fx_media_space_available()`

## 依赖组件

- ThreadX、FileX

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/fx-truncate --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/File/Truncate
cmake --build build/examples/fx-truncate
```

## 预期结果

- 写入 2048 B 后已用 2048 B；`fx_file_truncate(600)` 后剩余空间不变；`fx_file_truncate_release(300)` 后立刻回收 1536 B，且读回长度恰好为 300 B。
- 日志打印 `PASS: Truncate vs truncate_release verified`。

## 注意事项

- 在底层使用 LevelX 磨损均衡驱动时，优先调用 `fx_file_truncate_release()`，以便 FileX 通知底层释放废旧扇区。
