<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief LevelX NOR 逻辑扇区读写与释放示例说明。 -->

# LevelX NOR 逻辑扇区读写与释放（`LevelX/NOR/SectorReadWriteRelease`）

## 示例功能

演示 LevelX NOR 的核心扇区操作接口及内部映射计数变化：

1. 在有空闲物理扇区时，首次读取未映射逻辑扇区会建立映射并返回 `LX_SUCCESS`。核对全部 512 B 均为擦除值 `0xFF`，已映射扇区数加一，空闲扇区数减一。
2. 写入逻辑扇区 `0~3` 并逐字校验；
3. 覆写逻辑扇区 `1`，观察异地写（Copy-on-Write）使旧物理扇区转为废旧扇区（`obsolete_physical_sectors` 增加）；
4. 调用 `lx_nor_flash_sector_release()` 释放逻辑扇区 `2`，验证映射数降到 3，重复释放返回 `LX_SECTOR_NOT_FOUND`。再次读取会重新建立映射，并读回全 `0xFF`。

## 主要 API

- `lx_nor_flash_sector_write()`
- `lx_nor_flash_sector_read()`
- `lx_nor_flash_sector_release()`

## 依赖组件

- ThreadX、LevelX（NOR）

## 硬件要求

无需外部 NOR 芯片（软件模拟后端），已在[源地 CH32V307RCT6 的 32 KiB RAM 配置](../../README.md#实板验证范围)上运行。其他目标须核对链接结果和可用栈空间。

## 构建与运行

```powershell
cmake -G Ninja -B build/examples/lx-nor-rw --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=LevelX/NOR/SectorReadWriteRelease
cmake --build build/examples/lx-nor-rw
```

## 预期结果

- 日志打印各阶段 `mapped` / `obsolete` / `free` 物理扇区统计，最终输出 `PASS: NOR SectorReadWriteRelease verified`。

## 注意事项

- 传给 `lx_nor_flash_sector_read/write` 的缓冲区长度固定为 512 B 且应按 4 字节对齐（使用 `ULONG` 数组）。
