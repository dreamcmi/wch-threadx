<!-- SPDX-License-Identifier: Apache-2.0
     @file filex.md
     @brief FileX 文件系统的适配情况、读写验证和移植方法。 -->

# FileX 文件系统

## 适配情况

仓库使用 Eclipse ThreadX [FileX `v6.5.2.202603_rel`](https://github.com/eclipse-threadx/filex/tree/v6.5.2.202603_rel) 和官方 Generic 端口。应用通过 `FX_MEDIA` 访问卷，通过 `FX_FILE` 读写文件。换存储器时，挂载卷用的驱动不同，打开、读写和关闭文件的用法相同。

| 想验证什么 | 示例 | 复位后会怎样 |
| --- | --- | --- |
| 先在 SRAM 里跑通文件操作 | [FileX/Storage/RamDisk](../examples/FileX/Storage/RamDisk/example.c) 调用官方 `_fx_ram_driver`（完整 24 个示例见 [examples/FileX/](../examples/FileX/README.md)） | 重新建盘并验证文件 |
| 把文件保存在片内 Flash 或板载 SPI Flash | [FileX/Storage/NorFlash](../examples/FileX/Storage/NorFlash/example.c) 或 [LevelX/FileX/NorFileSystem](../examples/LevelX/FileX/NorFileSystem/example.c) 通过 [LevelX](levelx.md) 读写 NOR | 打开已有卷，保留持久化数据 |

上述示例使用 FAT12。RAM 盘只占用单片机的 SRAM，电脑上看不到 U 盘。真实 NOR 的可用配置与分区见 [LevelX 说明](levelx.md#适配情况)。

## 适配效果

| 目标 | 介质 | 验证情况 |
| --- | --- | --- |
| CH32V317WCU6 | 8 KiB RAM 盘 | Release、Debug 和开启 TraceX 的 Release 均通过仿真和实板验证 |
| CH32V203C8T6 | 旧版 4 KiB RAM 盘 | Release 和 Debug 通过仿真，未上板 |
| CH32V307VCT6 | RAM 盘 | TIM6 和硬浮点 ABI 组合通过编译和镜像检查 |
| CH32V307RCT6 开发板 | RAM、片内 Flash、外部 W25Q16 | 24 个 FileX 示例均已使用重定位镜像上板短测，见 [V307RC 实测](levelx.md#v307rc-实测) |

### 怎么看读写结果

`single-filex`、`single-filex-v317` 和 `dual-filex` 默认运行 [FileX/Storage/RamDisk](../examples/FileX/Storage/RamDisk/example.c)。工作线程格式化并挂载 RAM 盘，写入 `INFO.TXT` 和 256 字节的 `DATA.BIN`。卸载后检查引导签名，重新挂载，核对文本内容和二进制文件的 CRC-32。

查看调试器中的 `example_log_ring`，确认有 `PASS: RamDisk full persistence cycle verified`。之后 `example_count` 约每秒加 1，表示线程心跳。文件校验每次启动执行一次。

在自己的应用中用 `FX_OPEN_FOR_WRITE` 打开已有文件时，写指针位于文件末尾。要从头覆写，先调用 `fx_file_seek(&file, 0)`。

```c
EXAMPLE_CHECK(fx_file_open(&media, &file, file_path, FX_OPEN_FOR_WRITE));
EXAMPLE_CHECK(fx_file_seek(&file, 0));
EXAMPLE_CHECK(fx_file_write(&file, &value, sizeof(value)));
EXAMPLE_CHECK(fx_file_close(&file));
```

覆盖写不会截掉原有的尾部，读回校验时还要检查 `fx_file_current_file_size`。上面的 [EXAMPLE_CHECK](../examples/common/include/example_assert.h) 检查每个 API 的返回值。

## 如何移植代码到自己的项目中

### 1. 先跑通 RAM 盘

按[快速上手](../README.md#先跑起来)配好工具链，在仓库根目录执行下面的命令。

```powershell
python tools/fetch.py --target ch32v317wcu6 --filex
cmake --preset single-filex-v317
cmake --build --preset single-filex-v317
```

固件在 `build/examples/single-filex-v317/single.bin`。换其他单核料号时，先用对应料号准备依赖，再给 `single-release` 指定独立构建目录、`-DWCH_TARGET=<料号>` 和 `-DWCH_EXAMPLE=filex`。

单核 FileX 构建要求芯片至少有 20 KiB RAM。[RAM 盘配置](../examples/FileX/common/fx_example_common.h)预留 8 KiB 磁盘。RAM 不超过 24 KiB 时，扇区缓存为 1 KiB，工作线程栈为 1,536 字节。更大的目标两者各为 2 KiB。剩余空间还要放内核和控制块，最终以链接报告为准。Flash 不超过 128 KiB 时，单核 FileX 的 Debug 构建会加 `-Os` 并保留调试符号。

### 2. 在已有的 ThreadX 工程中加入 FileX

1. 参照 [filex.cmake](../cmake/single/filex.cmake) 编入 FileX 的 `common/src/*.c`，头文件路径加入 `common/inc` 和 `ports/generic/inc`。RAM 盘驱动在 `common/src/fx_ram_driver.c`。
2. 把 `configs/` 加入头文件搜索路径。库和应用都定义 `FX_INCLUDE_USER_DEFINE_FILE`，共用 [fx_user.h](../configs/fx_user.h)。`FX_MAX_SECTOR_CACHE` 限制缓存管理项的数量，H4 默认为 8，其他芯片默认为 4。[RAM 盘示例](../examples/FileX/common/fx_example_common.h)实际提供 2 或 4 个扇区的缓存。修改 `FX_MAX_SECTOR_CACHE` 会改变 `FX_MEDIA` 的大小，库和应用要一起重新编译。
3. 在 `tx_application_define()` 中调用一次 `fx_system_initialize()`，在线程里挂载介质。用 RAM 盘时，把 `ram_disk` 作为驱动参数传入，另用 `cache` 做扇区缓存，两块内存不能重叠。启动时调用一次 `fx_media_format()`，以后只调用 `fx_media_open()`，卸载时保留 `ram_disk`。
4. 参照[官方示例](https://github.com/eclipse-threadx/filex/blob/v6.5.2.202603_rel/samples/demo_filex.c)创建目录和文件。写完关闭文件，卷要继续使用时可调用 `fx_media_flush()` 把缓存写回介质。关闭文件、刷新和卸载都要检查返回值。使用 NOR 时，按 [LevelX 挂载步骤](levelx.md#在应用中使用)处理首次建卷。

## 排错

计数停住时先看 `wch_fault` 和 `example_log_ring`。`wch_fault` 等于 `0x20` 时，`wch_fault_detail` 记录出错的 API 返回值或内容断言的 `0xFF`。

排查任务调度问题时，可通过 `-DWCH_TRACE=ON` 启用 [TraceX](tracex.md)，根据链接余量调整缓冲大小和对象表项数。
