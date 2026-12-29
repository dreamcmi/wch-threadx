<!-- SPDX-License-Identifier: Apache-2.0
     @file levelx.md
     @brief LevelX 在 CH32H417QEU6 与 CH32V307RC 上的分区、实测与移植方法。 -->

# LevelX NOR Flash 磨损均衡

## 适配情况

CH32H417QEU6 使用 V5F 单核纯 M 态镜像和 `WCH_LEVELX_MEDIA=INTERNAL`。运行前查阅[片内 Flash 分区与备份](../boards/dual/README.md#片内-flash-存储分区)和[页大小与擦除值适配](../soc/ch32h4/README.md#片内-flash-适配)。[文件系统示例](../examples/LevelX/FileX/NorFileSystem/README.md)与[直接读写扇区示例](../examples/LevelX/NOR/DriverAdapter/README.md)使用不同的物理页。

CH32V307RCT6 开发板可以用片内 Flash 或板载 W25Q16 保存文件。[FileX+LevelX NOR 示例](../examples/LevelX/FileX/NorFileSystem/example.c) 支持 `WCH_LEVELX_MEDIA=INTERNAL/SPI/RAM`。用片内 Flash 时，重新烧录要避开文件分区。用 W25Q16 时，重新烧录单片机不会擦掉外部卷。其余示例见 [LevelX 索引](../examples/LevelX/README.md)。

[FileX](filex.md) 管理文件和目录，[LevelX `v6.5.2.202603_rel`](https://github.com/eclipse-threadx/levelx/tree/v6.5.2.202603_rel) 管理 NOR 上的扇区映射和块回收。以更新 `COUNT.BIN` 为例，FileX 仍然写同一个逻辑扇区，LevelX 把新数据写到空闲位置，更新映射。需要回收空间时，LevelX 搬走块中仍然有效的数据，再擦除整块。

### 分区和容量

| 介质 | 示例分区（含首尾） | 物理空间 | 交给 LevelX 的块 | FileX 卷容量 |
| --- | --- | ---: | ---: | ---: |
| 片内 Flash | `0x08040000–0x08047FFF` | 32 KiB | 7 × 4 KiB | 32 个扇区，16 KiB |
| SPI1 W25Q16 | `0x0F0000–0x0FFFFF` | 64 KiB | 15 × 4 KiB | 80 个扇区，40 KiB |

W25Q16 整片有 2 MiB，[示例](../boards/single/ch32v307/storage.c)只划出 64 KiB，共 16 块。第一块存卷标识。余下 15 块各用 512 B 存块头，每块可放 7 个数据扇区。驱动为回收预留至少两块，按[分区规则](../ports/levelx/README.md#分区布局)最多可分配 91 个扇区。示例取 80 个，每个 512 B，合计 40 KiB。

FileX 还要用一部分空间存放引导扇区、FAT 和根目录。要知道还能写多少字节，挂载后调用 `fx_media_space_available()`。

> [!WARNING]
> 烧录前先确认分区内没有需要保留的数据。片内示例要求 288 KiB 零等待 Flash、32 KiB RAM 的配置，程序限于前 128 KiB。下载时只擦程序占用的页，整片擦除会连同片内卷一起清掉。驱动不会改选项字或写保护。

## 适配效果

[片内驱动](../soc/ch32v30x/README.md#ch32v307rc-内部-flash)用 384 B RAM 缓存块头。新卷更新常用的扇区映射时，只需写一个半字。[SPI1 驱动](../boards/single/ch32v307/spi_bus.c)用轮询发送短命令，数据段达到 24 B 时改用 DMA1 通道 2 和 3。

### V307RC 实测

2026-12-29 在源地 CH32V307RCT6 开发板上使用重定位至 `0xE000` 的 Release 镜像实测，24 个 FileX 和 12 个 LevelX 示例的 40 个配置均通过短测。其中 34 个使用 RAM 介质，其余 6 个由 [NorFlash](../examples/FileX/Storage/NorFlash/README.md)、[NorFileSystem](../examples/LevelX/FileX/NorFileSystem/README.md) 和 [DriverAdapter](../examples/LevelX/NOR/DriverAdapter/README.md) 各跑片内 Flash 与外部 W25Q16。实板通过调试器复位并跳转启动，未做物理断电或真实 NAND 测试。

以下读写和性能数据来自 2026-12-28 的独立测试。CH32V307RCT6 开发板，CH32V307EVT-3.22，ThreadX `v6.5.2.202603b_rel`，FileX 和 LevelX 均为 `v6.5.2.202603_rel`。使用 WCH GCC 12.2.0、Release `-O3`、`rv32imac/ilp32`、纯 M 态测试。为保留原程序，实测固件重定位到板上空白区，使用与示例相同的存储驱动。

两种介质各跑了 24 轮。每轮先写一个 2,309 B 的文件，从偏移 509 开始覆盖 537 B，改名后卸载，再挂载核对全文。删除文件后再挂载一次。算上首次挂载，每个卷共挂载 49 次，启动计数文件始终能读回原值。

#### 连续覆写

在 96 MHz 下沿用上面测过的卷，反复写入并读回同一个 8 KiB 文件。共测 4 组，每组 6 轮，每个方向各传输 192 KiB。表中速率按总字节数除以累计耗时计算。写入计时包括关闭文件、刷新缓存和期间的块回收。每次读取前都重新挂载，读取只计 `fx_file_read()` 的耗时。

| 介质 | 读取（KiB/s） | 写入并刷新（KiB/s） | 写 8 KiB 最长耗时 |
| --- | ---: | ---: | ---: |
| 片内 Flash | 7,259 | 24.9 | 376.70 ms |
| SPI Flash | 3,398 | 69.3 | 155.55 ms |

#### 空白分区上的短测

从空白分区开始，连续 6 轮向同一个 8 KiB 文件写入不同数据。每轮都卸载、重新挂载并逐字节核对。表中速率按 8 KiB 除以单次耗时的中位数计算。TIM2 每 50 µs 计一次，96 MHz 下从片内 Flash 读完 8 KiB 只用 12～14 个计数，读速取近似值。

| 介质 | 8 MHz 读（KiB/s） | 8 MHz 写（KiB/s） | 96 MHz 读（KiB/s） | 96 MHz 写（KiB/s） |
| --- | ---: | ---: | ---: | ---: |
| 片内 Flash | 1,032 | 21.9 | 约 12,800 | 26.5 |
| SPI Flash | 294 | 57.6 | 3,596 | 346.3 |

持续写日志时，建议按[连续覆写](#连续覆写)的结果估算吞吐量。96 MHz 下，SPI Flash 在空白卷短测中写到 346.3 KiB/s，反复覆写、需要回收旧块时平均为 69.3 KiB/s。估算采集缓冲区大小时，还要考虑单次写入的等待时间。这次写 8 KiB 最长等了 155.55 ms。

## 如何移植代码到自己的项目中

### 1. 先在开发板上验证文件写入和重挂载

下面以 SPI Flash 为例。在仓库根目录执行，改用片内 Flash 时，把 `$preset` 换成 `single-levelx-v307-internal`。

```powershell
$preset = "single-levelx-v307-spi"
python tools/fetch.py --target ch32v307rct6 --levelx
cmake --preset $preset
cmake --build --preset $preset
```

核对并备份[测试分区](#分区和容量)后，烧录 `build/examples/<预设名>/single.bin`。两个预设均运行 [LevelX/FileX/NorFileSystem](../examples/LevelX/FileX/NorFileSystem/README.md)。示例在空白分区建卷，写入 `LX_NOR.TXT`，卸载后重新挂载并校验全部内容。成功日志包含 `[remount] verified LX_NOR.TXT`。复位后再次启动会先核对已有文件。若要验证启动计数，改用 [FileX/Storage/NorFlash](../examples/FileX/Storage/NorFlash/README.md)。

### 2. 在已有的 ThreadX 工程中加入 LevelX

先按 [FileX 移植步骤](filex.md#2-在已有的-threadx-工程中加入-filex) 加入 FileX 库。接着参照 [levelx.cmake](../cmake/single/levelx.cmake) 选择下面的文件。

| 用途 | 要加入的文件 |
| --- | --- |
| LevelX NOR | 官方 `common/src/lx_nor_flash_*.c`，排除 `lx_nor_flash_simulator.c`。头文件路径加入 `common/inc` |
| 两种介质共用 | [fx_wch_nor.c](../ports/levelx/fx_wch_nor.c)、[lx_wch_nor.c](../ports/levelx/lx_wch_nor.c) 和板级 [storage.c](../boards/single/ch32v307/storage.c) |
| 片内 Flash | 定义 `WCH_LEVELX_INTERNAL`，编入 [internal_nor.c](../soc/ch32v30x/internal_nor.c) 和 EVT 的 `ch32v30x_flash.c` |
| SPI Flash | 定义 `WCH_LEVELX_SPI`，编入 [spi_nor.c](../ports/storage/spi_nor.c) 和板级 [spi_bus.c](../boards/single/ch32v307/spi_bus.c) |

两种介质选一种。把 `ports/`、`ports/levelx/`、`configs/` 和 `boards/single/ch32v307/` 加入头文件搜索路径。使用片内 Flash 时还要加 `soc/`，以便 `storage.c` 引入 `ch32v30x/internal_nor.h`。库、驱动和应用共用 [lx_user.h](../configs/lx_user.h)，统一定义 `LX_INCLUDE_USER_DEFINE_FILE`。驱动靠控制块找到所属分区，LevelX 用的地址只参与偏移计算，不能打开 `LX_DIRECT_READ`。手动编译真实 NOR 文件系统示例时还要定义 `WCH_FILEX`、`WCH_LEVELX` 和 `WCH_LEVELX_HW`。

#### 在应用中使用

在 `example_init()`（由 `tx_application_define()` 调用）里依次调用 `fx_system_initialize()` 和 `lx_nor_flash_initialize()`。挂载、读写和卸载都会等待介质，放在同一个工作线程中执行。下面的代码用 [fx_wch_nor.h](../ports/levelx/fx_wch_nor.h) 和 [storage.h](../boards/single/ch32v307/storage.h) 中的接口查询卷的剩余字节数，调用 [EXAMPLE_CHECK()](../examples/common/include/example_assert.h) 检查返回值。

```c
static WCH_NOR_VOLUME volume;
static _Alignas(4) UCHAR cache[FX_MAX_SECTOR_CACHE * 512];

ULONG available;
EXAMPLE_CHECK(wch_nor_mount(&volume, &wch_board_nor, cache, sizeof(cache)));
EXAMPLE_CHECK(fx_media_space_available(&volume.media, &available));
EXAMPLE_CHECK(wch_nor_unmount(&volume));
```

卷对象首次使用前清零，缓存保留到卸载结束。挂载时先读卷标识，能识别就打开原卷。找不到标识时，驱动检查整个分区，确认全空白才建卷。分区含未知数据、格式化中断或已有卷打开失败时，驱动返回错误，不会自动重新格式化。

片内驱动在每次硬件擦写期间关闭中断，完成后恢复原状态。对中断延迟有要求时，要在实际负载下测最长延迟。跨扇区更新遇到断电可能只写入一部分，关键参数可轮换写入两份带序号和校验值的记录。实板已验证正常复位，尚未验证写入中途断电。

## 更换开发板或存储器

- 只换片选或分频，改 [storage_pins.h](../boards/single/ch32v307/storage_pins.h)。换 SPI 外设或重映射时，还要改 [spi_bus.c](../boards/single/ch32v307/spi_bus.c) 的复用、DMA 通道和状态位。当前接线见[开发板引脚表](../boards/single/ch32v307/README.md#ch32v307rct6-开发板的-flash-接线)。
- 换 SPI Flash，先核对完整 JEDEC ID、地址宽度、擦写指令和时序，再改 [spi_nor_id.h](../ports/storage/spi_nor_id.h)。当前只接受 `EF 40 15`。不同指令集的器件按 [NOR 接口](../ports/storage/README.md#换板接线) 另写驱动。
- 移动分区或调整容量，先导出文件，再按[分区布局](../ports/levelx/README.md#分区布局)修改 [storage.c](../boards/single/ch32v307/storage.c) 的起点、字节数和逻辑扇区数。当前每个物理驱动同一时间只能绑定一个分区。
- 新增板型时，在 [levelx.cmake](../cmake/single/levelx.cmake) 指定板级目录，同步更新[目标检查](../cmake/single/target.cmake)、[启动文件生成脚本](../tools/single/prepare.py)和 [MRS3 导出检查](../tools/mrs.py)。

片内旧卷继续用原格式追加记录。新卷使用[紧凑块头](../soc/ch32v30x/README.md#ch32v307rc-内部-flash)，旧固件读不了，回退前要先导出文件。外部 NOR 的布局保持不变。

## 排错

| 现象 | 先查哪里 |
| --- | --- |
| 计数停在 1 | `FileX/Storage/NorFlash` 每次启动更新一次 `BOOTCNT.BIN`，`LevelX/FileX/NorFileSystem` 验证的是 `LX_NOR.TXT` |
| 每次下载都从 1 开始 | 核对两次烧录的预设和分区，检查下载器是否整片擦除了内部 Flash |
| `wch_fault = 0x20` | 从 `wch_fault_detail` 取 API 返回值，`0xFF` 也可能来自内容断言。先看 `example_log_ring` 的失败位置。LevelX 的首个错误记在 `volume.nor.error` |
| 片内挂载失败 | 核对容量、写保护和分区已有内容。擦写失败时查看 `wch_internal_nor_fault` 的物理地址、状态、预期值、读回值和 EVT 返回值 |
| 外部 Flash 识别失败 | 核对 PA2 片选、SPI1 复用和 `wch_spi_nor_id()`，确认没有其他线程在用同一条总线 |
