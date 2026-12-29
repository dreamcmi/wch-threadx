<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 和 LevelX 之间的同步 NOR 介质接口及驱动约束。 -->

# LevelX NOR 驱动

| 接口 | 职责 |
| --- | --- |
| [fx_wch_nor.h](fx_wch_nor.h)、[fx_wch_nor.c](fx_wch_nor.c) | 管理 FileX 建卷、挂载和卸载，把读、写和释放扇区请求交给 LevelX |
| [lx_wch_nor.h](lx_wch_nor.h)、[lx_wch_nor.c](lx_wch_nor.c) | 检查卷标识与空白状态，把 LevelX 虚拟地址和块号换算为分区内偏移 |
| [nor.h](../storage/nor.h) | 定义分区参数和初始化、读、编程、擦除四个回调。[板级代码](../../boards/single/ch32v307/storage.c)选择具体驱动 |

## 调用顺序

1. 在 `tx_application_define()` 中各调用一次 `fx_system_initialize()` 和 `lx_nor_flash_initialize()`。
2. 在独占介质的工作线程里调用 `wch_nor_mount(&volume, &wch_board_nor, cache, sizeof(cache))`。卷对象 `WCH_NOR_VOLUME` 首次使用前清零。卷、驱动描述和缓存一直保留到卸载结束。接口会阻塞，不能在中断里使用。
3. 把 `&volume.media` 传给 FileX。4 字节对齐的数据直接传给 LevelX，未对齐时用卷内的 512 B 缓冲中转。块回收使用单独的缓冲。删除文件时 FileX 通过 `FX_DRIVER_RELEASE_SECTORS` 通知 LevelX 释放扇区。
4. 关闭文件，按需调用 `fx_media_flush(&volume.media)`，检查 `wch_nor_unmount(&volume)` 的返回值。卸载先关 FileX，再关 LevelX。若 FileX 刷新失败并中止介质，卸载仍会释放 LevelX 并返回错误。

卷的驱动状态由 `lx_nor_flash_open_extended()` 传给各回调。首次底层故障记入 `volume.nor.error`，后续扇区读写、释放和刷新返回错误。检查介质后再挂载，切勿忽略错误继续写入。每个示例只选一个物理驱动，见 [levelx.cmake](../../cmake/single/levelx.cmake)。

## 分区布局

每个分区第一个 4 KiB 块保留给卷标识。首次打开前由底层驱动检查空白状态。只有 FileX 完成格式化后才写入标识。未知内容、格式化中断或已有卷打开失败均交由调用者处理。分区至少 5 块，逻辑扇区数至少 8，最多为 `(物理块数 - 3) × 7`，给块回收留出至少两块。

其余块交给 LevelX。一个块内有一个 512 B 的头部和七个数据扇区。LevelX 的基址仅用于换算偏移，两种介质都通过回调访问。禁止打开 `LX_DIRECT_READ`。移植时保持上游库和应用共用 [lx_user.h](../../configs/single/lx_user.h) 和 [fx_user.h](../../configs/single/fx_user.h)。

- [片内 Flash](../../soc/single/ch32v30x/README.md#ch32v307rc-内部-flash) 在芯片层转换擦除值和块头记录。物理编码依赖当前版本 LevelX 的布局，改扇区或块大小时须重新核对。
- [外部 SPI NOR](../storage/spi_nor.c) 直接保存 LevelX 格式。写操作按页拆分，先检查目标位能否从 1 变为 0，再读回比对。擦除后复读整个 4 KiB 块。长时间忙时通过板级回调让出处理器。

见[启动计数示例](../../examples/FileX/Storage/NorFlash/README.md)、[文件重挂载示例](../../examples/LevelX/FileX/NorFileSystem/README.md)和[使用说明](../../docs/levelx.md)。
