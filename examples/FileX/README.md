<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief FileX 示例总索引、通用约定及外设存储移植说明。 -->

# Eclipse FileX 示例集（`examples/FileX/`）

本目录收录 **24 个**覆盖 Eclipse FileX 核心能力的独立可执行示例，全部基于统一初始化入口 `UINT example_init(void)` 与静态内存分配实现，可直接通过 `-DWCH_EXAMPLE=FileX/<分类>/<名称>` 编译运行。

## 实板验证范围

源地 CH32V307RCT6（288 KiB Flash、32 KiB RAM）和 CH32H417QEU6（V3F 引导、V5F 单核纯 M 态）均已分批跑过这 24 个示例。首次体验可用 `single-filex` 或 `dual-filex` 运行 [RAM 盘](Storage/RamDisk/README.md)。单核构建的 20 KiB RAM 下限只用于配置检查，实际占用还取决于缓存、线程栈和所选介质。

- 23 个示例将存储介质放在 RAM 中，包括 [NAND 模拟](Storage/NandFlashSimulated/README.md)和[容错写入](FaultTolerance/FaultTolerantWrite/README.md)。重挂载验证发生在同一次启动内，未测试真实 NAND 或突然断电。
- [NorFlash](Storage/NorFlash/README.md) 使用真实介质。V307RC 片内 Flash、板载 W25Q16 和 H417 片内 Flash 都验证了计数写入、复位读回和 CRC-32。V307RC 共测 25 个 FileX 配置，其中两种真实介质分别构建。
- 为保留 V307RC 原程序，实测镜像重定位至空白区并由调试器启动。标准构建从地址 0 开始，烧录会覆盖原程序。换固件前先核对目标、备份程序与数据，确认[分区用途](../LevelX/README.md#真实-nor-分区)。

## 公共辅助模块（`common/`）

| 文件 | 用途 |
| --- | --- |
| [`common/fx_example_common.h`](common/fx_example_common.h) | 定义 `FX_EX_RAM_VOLUME`、扇区/缓存/栈容量自适应宏、CRC-32 与状态码字符串转换接口 |
| [`common/fx_example_common.c`](common/fx_example_common.c) | 实现标准 RAM Disk 格式化/打开/关闭辅助、IEEE CRC-32 与 `fx_ex_status_str()` |

> **关键约束**：FileX 内部使用 ThreadX 互斥量与定时器，必须在 `example_init()` 中调用 `fx_system_initialize()` 并创建工作线程，所有 `fx_media_*` / `fx_file_*` / `fx_directory_*` 调用**一律在 ThreadX 线程上下文中执行**。

## 示例总览（共 24 个）

### 1. 介质管理（`Media/`）

| 序号 | 示例路径 | 功能说明 | 存储后端 |
| --- | --- | --- | --- |
| 1 | [`FileX/Media/InitOpenClose`](Media/InitOpenClose/README.md) | `fx_system_initialize()`、介质格式化、打开、关闭与免格式化重开 | RAM Disk |
| 2 | [`FileX/Media/Format`](Media/Format/README.md) | FAT12 格式化参数、引导扇区与根目录卷标读取及修改 | RAM Disk |
| 3 | [`FileX/Media/FreeSpace`](Media/FreeSpace/README.md) | `fx_media_space_available()` 与 64 位扩展查询、写删前后空间核算 | RAM Disk |

### 2. 文件操作与工程模式（`File/`）

| 序号 | 示例路径 | 功能说明 | 存储后端 |
| --- | --- | --- | --- |
| 4 | [`FileX/File/CreateDelete`](File/CreateDelete/README.md) | 文件创建、重复创建报错校验、信息查询与删除后 `FX_NOT_FOUND` 校验 | RAM Disk |
| 5 | [`FileX/File/OpenCloseReadWrite`](File/OpenCloseReadWrite/README.md) | 文件打开、写入、关闭、读回逐字节比对与 `FX_END_OF_FILE` 检测 | RAM Disk |
| 6 | [`FileX/File/Append`](File/Append/README.md) | 演示 `FX_OPEN_FOR_WRITE` 自动定位至文件尾的追加语义 | RAM Disk |
| 7 | [`FileX/File/Rename`](File/Rename/README.md) | 同目录改名与跨子目录移动（`fx_file_rename()`） | RAM Disk |
| 8 | [`FileX/File/Seek`](File/Seek/README.md) | 绝对定位 `fx_file_seek()` 与 4 种 `fx_file_relative_seek()` 方向 | RAM Disk |
| 9 | [`FileX/File/Truncate`](File/Truncate/README.md) | 对比 `fx_file_truncate()`（保簇）与 `fx_file_truncate_release()`（释簇） | RAM Disk |
| 10 | [`FileX/File/SizeAttributes`](File/SizeAttributes/README.md) | 文件大小查询、`FX_READ_ONLY`/`FX_HIDDEN`/`FX_ARCHIVE` 属性读写与只读拦截 | RAM Disk |
| 11 | [`FileX/File/Timestamp`](File/Timestamp/README.md) | 系统时钟设置、新建文件自动时间戳与 `fx_file_date_time_set()` 显式修改 | RAM Disk |
| 12 | [`FileX/File/LongFileName`](File/LongFileName/README.md) | 长文件名（LFN）读写及与 8.3 短名双向转换 | RAM Disk |
| 13 | [`FileX/File/MultiThreadAccess`](File/MultiThreadAccess/README.md) | 多线程共享同一 `FX_MEDIA` 并发安全读写独立文件 | RAM Disk |
| 14 | [`FileX/File/DataLogger`](File/DataLogger/README.md) | 定长结构化传感器日志连续落盘、回放与 CRC-32 / 统计校验 | RAM Disk |
| 15 | [`FileX/File/RingLog`](File/RingLog/README.md) | 固定容量循环日志文件（带头索引，满槽回绕覆盖不增长容量） | RAM Disk |
| 16 | [`FileX/File/ChunkedTransfer`](File/ChunkedTransfer/README.md) | 4 KiB 分块写入、非对齐 192 B 分块读回与流式 CRC-32 校验 | RAM Disk |

### 3. 目录与路径（`Directory/`）

| 序号 | 示例路径 | 功能说明 | 存储后端 |
| --- | --- | --- | --- |
| 17 | [`FileX/Directory/CreateDeleteRename`](Directory/CreateDeleteRename/README.md) | 多级目录创建、非空目录删除拒绝（`FX_DIR_NOT_EMPTY`）、改名与清理 | RAM Disk |
| 18 | [`FileX/Directory/PathNavigation`](Directory/PathNavigation/README.md) | 全局默认目录与线程局部路径（`FX_LOCAL_PATH`）隔离 | RAM Disk |
| 19 | [`FileX/Directory/TraverseSearch`](Directory/TraverseSearch/README.md) | `fx_directory_first/next_full_entry_find()` 遍历与后缀筛选搜索 | RAM Disk |

### 4. 缓存与容错（`Cache/`、`FaultTolerance/`）

| 序号 | 示例路径 | 功能说明 | 存储后端 |
| --- | --- | --- | --- |
| 20 | [`FileX/Cache/SectorCacheFlush`](Cache/SectorCacheFlush/README.md) | 扇区缓存脏计数、`fx_media_flush()` 显式落盘与 `fx_media_cache_invalidate()` | RAM Disk |
| 21 | [`FileX/FaultTolerance/FaultTolerantWrite`](FaultTolerance/FaultTolerantWrite/README.md) | FileX 容错日志与双副本配置，重挂载后按版本及 CRC-32 选取记录 | RAM Disk（16 或 24 扇区） |

### 5. 存储介质集成（`Storage/`）

| 序号 | 示例路径 | 功能说明 | 存储后端 |
| --- | --- | --- | --- |
| 22 | [`FileX/Storage/RamDisk`](Storage/RamDisk/README.md) | RAM Disk 建卷、多文件读写、引导签名检验与免格式化重挂载 | RAM Disk |
| 23 | [`FileX/Storage/NorFlash`](Storage/NorFlash/README.md) | H417QEU6 片内或 V307RC 片内/SPI NOR Flash 持久化计数 | **真实 NOR 硬件** |
| 24 | [`FileX/Storage/NandFlashSimulated`](Storage/NandFlashSimulated/README.md) | FileX 挂载 LevelX NAND RAM 模拟器完整流程 | **RAM 软件模拟 NAND** |

## 关于 SD 卡（SDIO/SPI SD）与真实硬件 NAND 的移植说明

当前没有 SD 卡或硬件 NAND 驱动。接入真实 SD 卡（SDIO / SPI）或外部并行/SPI NAND 芯片时，需在板级层提供相应驱动。

1. **SD 卡（SDIO / SPI 块设备）**：直接向 `fx_media_open()` 提供自定义 FileX 块驱动函数 `void board_sd_driver(FX_MEDIA *media)`，处理 `FX_DRIVER_INIT`、`FX_DRIVER_UNINIT`、`FX_DRIVER_BOOT_READ/WRITE`、`FX_DRIVER_READ/WRITE`、`FX_DRIVER_FLUSH` 与 `FX_DRIVER_ABORT`（可参考上游 `_fx_ram_driver` 与 `ports/levelx/fx_wch_nor.c`）。SD 卡内置 FTL 磨损均衡与坏块管理，**无需**再叠加 LevelX。
2. **外部真实 NAND Flash（SPI NAND / FSMC NAND）**：禁止让 FileX 直接写原始 NAND；须通过 LevelX NAND 适配层（参考 `examples/LevelX/README.md` 与 `examples/LevelX/common/lx_example_common.c`）实现页读写、块擦除、OOB/Spare 读写、坏块表与 ECC 校验，再通过 FileX 桥接驱动挂载。
