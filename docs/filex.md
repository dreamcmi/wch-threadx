<!-- SPDX-License-Identifier: Apache-2.0
     @file filex.md
     @brief FileX 文件系统的适配情况、读写验证和移植方法。 -->

# FileX 文件系统

## 适配情况

仓库使用 Eclipse ThreadX [FileX `v6.5.2.202603_rel`](https://github.com/eclipse-threadx/filex/tree/v6.5.2.202603_rel) 和官方 Generic 端口。应用通过 `FX_MEDIA` 访问卷，通过 `FX_FILE` 读写文件。换存储器时，挂载卷用的驱动不同，打开、读写和关闭文件的用法相同。

| 想验证什么 | 示例 | 复位后会怎样 |
| --- | --- | --- |
| 先在 SRAM 里跑通目录和文件操作 | [filex.c](../examples/single/filex.c) 调用官方 `_fx_ram_driver` | 重新建盘，计数从 1 开始 |
| 把文件保存在片内 Flash 或板载 SPI Flash | [levelx.c](../examples/single/levelx.c) 通过 [LevelX](levelx.md) 读写 NOR | 打开已有卷，在上次计数的基础上加 1 |

两个示例都使用 FAT12，运行在单核纯 M 态。RAM 盘只占用单片机的 SRAM，电脑上看不到 U 盘。

## 适配效果

| 目标 | 介质 | 验证情况 |
| --- | --- | --- |
| CH32V317WCU6 | 8 KiB RAM 盘 | Release、Debug 和开启 TraceX 的 Release 均通过仿真和实板验证 |
| CH32V203C8T6 | 4 KiB RAM 盘 | Release 和 Debug 通过仿真，未上板 |
| CH32V307VCT6 | RAM 盘 | TIM6 和硬浮点 ABI 组合通过编译和镜像检查 |
| CH32V307RCT6 开发板 | 片内 Flash、外部 W25Q16 | 两个卷都通过文件读写、重挂载和复位验证，见 [V307RC 实测](levelx.md#v307rc-实测) |

### 怎么看读写结果

运行 `single-filex-v317`，在调试器里看 `example_count`。第一轮成功后它变成 1，之后约每秒加 1。复位后 RAM 盘会重新格式化，计数也从 1 开始。

[示例](../examples/single/filex.c)在进入循环前创建 `LOG/COUNT.BIN`，每轮用下面四行代码覆盖上一次的计数。用 `FX_OPEN_FOR_WRITE` 打开已有文件时，写指针在文件末尾。如果省掉 `fx_file_seek()`，文件每轮都会多出 4 字节。

```c
example_check(fx_file_open(&media, &file, file_path, FX_OPEN_FOR_WRITE));
example_check(fx_file_seek(&file, 0));
example_check(fx_file_write(&file, &value, sizeof(value)));
example_check(fx_file_close(&file));
```

线程随后卸载 RAM 盘，重新挂载并读回文件。覆盖写不会截掉原有的尾部，所以还要检查 `fx_file_current_file_size`。只有文件总长和实际读回长度都等于 4 字节，且读回的值与写入值相同，线程才更新 `example_count`。

## 如何移植代码到自己的项目中

### 1. 先跑通 RAM 盘

按[快速上手](../README.md#先跑起来)配好工具链，在仓库根目录执行下面的命令。最后一行用于导出 MRS3 工程。

```powershell
python tools/fetch.py --target ch32v317wcu6 --filex
cmake --preset single-filex-v317
cmake --build --preset single-filex-v317
python tools/mrs.py build/examples/single-filex-v317
```

固件在 `build/examples/single-filex-v317/single.bin`。换其他单核料号时，先用对应料号准备依赖，再给 `single-release` 指定独立构建目录、`-DWCH_TARGET=<料号>` 和 `-DWCH_EXAMPLE=filex`。

RAM 盘示例要求芯片至少有 20 KiB RAM。刚好 20 KiB 时分给磁盘 4 KiB，更多时分给磁盘 8 KiB。两种配置都另占 2 KiB 扇区缓存和 4 KiB 线程栈，剩余空间还要放内核和控制块，最终以链接报告为准。Flash 不超过 64 KiB 时，Debug 构建会加 `-Os` 并保留调试符号。

### 2. 在已有的 ThreadX 工程中加入 FileX

1. 参照 [filex.cmake](../cmake/single/filex.cmake) 编入 FileX 的 `common/src/*.c`，头文件路径加入 `common/inc` 和 `ports/generic/inc`。RAM 盘驱动在 `common/src/fx_ram_driver.c`。
2. 库和应用都定义 `FX_INCLUDE_USER_DEFINE_FILE`，共用 [fx_user.h](../configs/single/fx_user.h)。`FX_MAX_SECTOR_CACHE` 设为 4，对应 4 个 512 B 扇区。这个宏会改变 `FX_MEDIA` 的大小，调整后要一起重编。
3. 在 `tx_application_define()` 中调用一次 `fx_system_initialize()`，在线程里挂载介质。用 RAM 盘时，把 `ram_disk` 作为驱动参数传入，另用 `cache` 做扇区缓存，两块内存不能重叠。启动时调用一次 `fx_media_format()`，以后只调用 `fx_media_open()`，卸载时保留 `ram_disk`。
4. 参照[官方示例](https://github.com/eclipse-threadx/filex/blob/v6.5.2.202603_rel/samples/demo_filex.c)创建目录和文件。写完关闭文件，卷要继续使用时可调用 `fx_media_flush()` 把缓存写回介质。关闭文件、刷新和卸载都要检查返回值。使用 NOR 时，按 [LevelX 挂载步骤](levelx.md#在应用中使用)处理首次建卷。

## 排错

计数停住时先看 `wch_fault`。它等于 `0x20` 时，`wch_fault_detail` 记录出错的 API 返回值。文件总长、读回长度或内容不符时，示例填入 `FX_FILE_CORRUPT`（`0x08`）。

打开 [TraceX](tracex.md) 可以按顺序查看写入、卸载、挂载和读回事件。RAM 盘示例的对象表固定用 6 项。反复挂载会复用同一个文件对象，多留空槽时 ThreadX 可能把同一地址登记两次。旧构建目录若缓存了 16 项，执行 `cmake --preset single-filex-v317 -DWCH_TRACE=ON -UWCH_TRACE_OBJECTS`，再重新构建。
