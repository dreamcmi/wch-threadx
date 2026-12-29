<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief LevelX 示例总索引、驱动分层设计与真实硬件适配说明。 -->

# Eclipse LevelX 示例集（`examples/LevelX/`）

本目录收录 **12 个**覆盖 Eclipse LevelX NOR、NAND 磨损均衡、掉电恢复、坏块与 ECC 管理以及 FileX 联合文件系统的独立示例，全部采用统一入口 `UINT example_init(void)` 与静态分配，通过 `-DWCH_EXAMPLE=LevelX/<分类>/<名称>` 独立编译。

## 实板验证范围

源地 CH32V307RCT6（288 KiB Flash、32 KiB RAM）和 CH32H417QEU6（V3F 引导、V5F 单核纯 M 态）均已分批跑过这 12 个示例。V307RC 共测 15 个 LevelX 配置，其中 11 个用 RAM 模拟介质，另外 4 个分别在片内 Flash 和板载 W25Q16 上运行 [NorFileSystem](FileX/NorFileSystem/README.md) 和 [DriverAdapter](NOR/DriverAdapter/README.md)。H417 的真实介质仅验证了 960 KiB 布局的片内 Flash。

初次运行可选 `single-levelx-ram`（V307RC 的 NOR 磨损均衡）或 `dual-levelx`（H417 的 RAM NOR 文件系统）。坏块、ECC、擦除分布和中断恢复示例的结论只适用于各自的 RAM 模型。未做真实 NAND、物理断电或长期寿命试验。

## 真实 NOR 分区

| 板型与介质 | FileX 卷 | 裸扇区示例 |
| --- | --- | --- |
| [源地 V307RC](../../boards/single/ch32v307/README.md)，`INTERNAL` | 288 KiB Flash 配置末尾的 32 KiB，`0x08040000–0x08047FFF` | 使用左列同一分区 |
| 源地 V307RC，`SPI` | W25Q16 的 64 KiB，`0x0F0000–0x0FFFFF` | 使用左列同一分区 |
| [H417QEU6](../../boards/dual/README.md#片内-flash-存储分区)，`INTERNAL` | 第 104～111 页 | 独立的第 112～119 页 |

[FileX 存储计数](../FileX/Storage/NorFlash/README.md)和 [NorFileSystem](FileX/NorFileSystem/README.md) 可共用 FAT12 卷。[DriverAdapter](NOR/DriverAdapter/README.md) 直接写逻辑扇区 0。**在 V307RC 上切换到裸扇区示例前，必须为它准备独立的空白空间，或保留它原有的专用卷。** 两种介质均实测拒绝覆盖已有 FAT12 卷，拒绝前后分区内容一致。不要通过删除文件来腾出裸扇区。

V307RC 实测使用重定位镜像，由调试器复位后跳转启动。默认镜像从地址 0 开始。换固件或烧录失败后重试前，先备份并核对原程序与完整数据分区。普通复位后的数据保留不能保证重新下载后的数据保留。

## 公共辅助模块（`common/`）

| 文件 | 用途 |
| --- | --- |
| [`common/lx_example_common.h`](common/lx_example_common.h) | 定义紧凑 RAM 模拟 NOR / NAND Flash 结构、掉电故障注入接口、坏块/比特翻转注入接口与 FileX 桥接驱动声明 |
| [`common/lx_example_common.c`](common/lx_example_common.c) | 实现符合 LevelX 6.5.2 控制块传参规范的紧凑 RAM NOR/NAND 模拟器（严格检查 1→0 编程约束、256B 软件 ECC）与 `fx_ex_lx_*_sim_driver()` |

> **内存裁剪说明**：上游 `lx_nand_flash_simulator.c` 静态占用约 138 MiB，无法直接编译到 MCU。本仓 `lx_example_common.c` 按 `WCH_RAM_KB` 自动缩放：
> - **RAM 模拟 NOR**：`<= 32 KiB` RAM 目标为 4 块 × 4 扇区 × 512 B（8 KiB）；`> 32 KiB` 目标为 6 块 × 8 扇区 × 512 B（24 KiB）。
> - **RAM 模拟 NAND**：`<= 32 KiB` RAM 目标为 12 块 × 8 页 × (128 B + 12 B Spare)（≈ 13.1 KiB）；`> 32 KiB` 目标为 12 块 × 8 页 × (512 B + 16 B Spare)（≈ 49.5 KiB）。

## 示例总览（共 12 个）

### 1. NOR Flash 磨损均衡与掉电恢复（`NOR/`）

| 序号 | 示例路径 | 功能说明 | 介质后端 |
| --- | --- | --- | --- |
| 1 | [`LevelX/NOR/InitFormat`](NOR/InitFormat/README.md) | `lx_nor_flash_initialize/open/close/format` 完整初始化与重建周期 | RAM 模拟 NOR |
| 2 | [`LevelX/NOR/SectorReadWriteRelease`](NOR/SectorReadWriteRelease/README.md) | 首读建映射、异地覆写、重复释放返回 `LX_SECTOR_NOT_FOUND`，重读全 FF | RAM 模拟 NOR |
| 3 | [`LevelX/NOR/WearLeveling`](NOR/WearLeveling/README.md) | 热点扇区高频覆写 + 冷数据保持，统计各物理块擦除分布 | RAM 模拟 NOR |
| 4 | [`LevelX/NOR/RamSimulator`](NOR/RamSimulator/README.md) | 演示 NOR 1→0 编程规则、拦截 0→1 非法写及 LevelX 抽象机制 | **RAM 软件模拟 NOR** |
| 5 | [`LevelX/NOR/DriverAdapter`](NOR/DriverAdapter/README.md) | H417QEU6 片内或 V307RC 片内/SPI NOR，先校验旧卷再写扇区 0 | **真实 NOR 硬件** |
| 6 | [`LevelX/NOR/PowerLossRecovery`](NOR/PowerLossRecovery/README.md) | 注入写数据体/写映射/提交后三类模拟掉电，验证重开原子回滚与前滚 | RAM 模拟 NOR |

### 2. NAND Flash 管理、坏块与 ECC（`NAND/`）

| 序号 | 示例路径 | 功能说明 | 介质后端 |
| --- | --- | --- | --- |
| 7 | [`LevelX/NAND/InitReadWriteRelease`](NAND/InitReadWriteRelease/README.md) | NAND 格式化、打开、逻辑扇区写/读/覆写/释放与免格式化重开 | RAM 模拟 NAND |
| 8 | [`LevelX/NAND/BadBlockAndEcc`](NAND/BadBlockAndEcc/README.md) | 出厂坏块跳过管理 + 256B ECC 计算、1-bit 翻转自动纠正与 2-bit 检错 | RAM 模拟 NAND |
| 9 | [`LevelX/NAND/WearLeveling`](NAND/WearLeveling/README.md) | 热点扇区反复覆写并统计多物理块擦除轮换分布 | RAM 模拟 NAND |
| 10 | [`LevelX/NAND/RamSimulator`](NAND/RamSimulator/README.md) | LevelX 6.5.2 NAND 驱动回调、OOB 布局、工作内存与批量页 API 详解 | **RAM 软件模拟 NAND** |

### 3. FileX + LevelX 联合文件系统（`FileX/`）

| 序号 | 示例路径 | 功能说明 | 介质后端 |
| --- | --- | --- | --- |
| 11 | [`LevelX/FileX/NorFileSystem`](FileX/NorFileSystem/README.md) | FileX + LevelX NOR 联合挂载与读写（支持 `WCH_LEVELX_MEDIA=INTERNAL/SPI/RAM`） | **真实 NOR 硬件 / RAM 模拟** |
| 12 | [`LevelX/FileX/NandFileSystem`](FileX/NandFileSystem/README.md) | FileX + LevelX NAND 联合挂载、删文件触发扇区释放与重挂载校验 | **RAM 软件模拟 NAND** |

## 驱动层与应用层分离原则及真实硬件说明

本仓库坚持“**硬件驱动层—LevelX 适配层—应用/文件系统层**”严格分离：

1. **真实 NOR 硬件**：CH32H417QEU6 的[片内 Flash](../../boards/dual/README.md#片内-flash-存储分区)由 `soc/dual/internal_nor.c` 提供同步读写。CH32V307RC 的片内 Flash 与板载 W25Q16 SPI Flash 分别由 `soc/single/ch32v30x/internal_nor.c` 和 `ports/storage/spi_nor.c` 实现底层 `WCH_NOR_DRIVER`。三者共用[LevelX 与 FileX 适配层](../../ports/levelx/README.md)。
2. **真实 NAND 硬件移植要求**　当前仅提供 RAM 模拟器。对接真实 SPI NAND 或并行 NAND 芯片时，可参照 [模拟器的 NAND 回调表](common/lx_example_common.c)。
   - 启用 `LX_NAND_ENABLE_CONTROL_BLOCK_FOR_DRIVER_INTERFACE` 以支持多实例与自定义上下文指针；
   - 必须实现 `pages_read` / `pages_write` / `pages_copy` 及单页/擦除/坏块/OOB 回调；
   - 根据 NAND 芯片手册的 Spare/OOB 偏移填写 `spare_data1`（≥ 4 B）、`spare_data2`（≥ 2 B）并避开出厂坏块字节与片内 ECC 校验字节。
