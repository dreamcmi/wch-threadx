<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 扇区缓存、刷新与失效示例说明。 -->

# FileX 扇区缓存刷新与失效（`FileX/Cache/SectorCacheFlush`）

## 示例功能

演示 FileX 逻辑扇区缓存（Sector Cache）的工作原理与主动控制手段：

1. 查看 `fx_media_open()` 根据缓冲大小自动划分的缓存扇区数量；
2. 写入文件后观察缓存中的脏扇区计数，调用 `fx_media_flush()` 将脏扇区全部落盘并归零；
3. 连续读取同一文件观察缓存命中统计；
4. 调用 `fx_media_cache_invalidate()` 清空所有有效缓存项，验证再次读取触发缓存未命中并从底层介质重新加载数据。

## 主要 API

- `fx_media_flush()`
- `fx_media_cache_invalidate()`
- `FX_MEDIA` 内置缓存与统计字段

## 依赖组件

- ThreadX、FileX

## 必要配置宏

- `FX_MAX_SECTOR_CACHE`（[fx_user.h](../../../../configs/fx_user.h) 在 H4 上默认为 8，其他目标默认为 4）

## 硬件要求

无需外部存储硬件，已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/fx-cache --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=FileX/Cache/SectorCacheFlush
cmake --build build/examples/fx-cache
```

## 预期结果

- 日志打印 `before flush` / `after flush` 的脏扇区数与底层写次数变化、失效前后的读命中/未命中统计，以及 `PASS: SectorCacheFlush verified`。

## 注意事项

- 在可能突然掉电的设备上，关键业务数据写入后务必显式调用 `fx_media_flush()`，而不要依赖缓存被动换出。
- `fx_media_cache_invalidate()` 会先刷新脏扇区再使缓存项失效，不会丢弃已写入但尚未落盘的数据。
