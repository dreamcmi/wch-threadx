<!-- SPDX-License-Identifier: Apache-2.0
     @file filex.md
     @brief FileX RAM 盘的构建、读写验证和移植方法。 -->

# FileX RAM 盘

## 适配情况

[单核示例](../examples/single/filex.c)用片内 SRAM 模拟一块 FAT12 磁盘。启动时格式化一次，运行中卸载再挂载，文件还在。复位后会重新格式化，掉电也会丢失数据。示例不访问 Flash 或 SD 卡，电脑上也不会出现 U 盘。

CH32V317WCU6 的 Release、Debug 和开启 TraceX 的 Release 固件已通过离线仿真和实板验证。CH32V203C8T6 的 Release 和 Debug 固件已通过离线仿真。CH32V307VCT6 用 TIM6 和硬浮点 ABI 做了编译和镜像检查。

## 编译和运行

按[快速上手](../README.md#先跑起来)准备好工具链，在仓库根目录运行以下命令。

```powershell
python tools/fetch.py --target ch32v317wcu6 --filex
cmake --preset single-filex-v317
cmake --build --preset single-filex-v317
```

固件在 `build/examples/single-filex-v317/single.bin`。需要 MRS3 工程时，运行 `python tools/mrs.py build/examples/single-filex-v317`。

换用其他单核目标时，按料号准备依赖，另建构建目录，指定 `-DWCH_EXAMPLE=filex` 并保持纯 M 态。示例至少需要 20 KiB RAM，最终能否放下还要看链接结果。20 KiB RAM 的型号用 4 KiB 盘，其余用 8 KiB 盘。两种配置都另留 2 KiB 扇区缓存和 4 KiB 线程栈。 如果 Flash 不超过 64 KiB，CMake 会给 FileX 示例的 Debug 构建加上 `-Os`，保留调试符号。

## 怎么看读写结果

用调试器看 `example_count`。第一轮成功后它变成 1，此后约每秒加 1。线程每轮把 4 字节计数写入 `LOG/COUNT.BIN`，关闭文件和卷，再重新挂载并打开文件。只有文件总长和实际读回长度都是 4 字节，且计数值与写入时一致，才更新 `example_count`。

用 `FX_OPEN_FOR_WRITE` 打开已有文件时，写指针指向末尾。示例每轮都先调用 `fx_file_seek(&file, 0)`，从文件开头覆盖原计数。覆盖写不会截掉多余的尾部数据，所以重新打开后还要检查 `fx_file_current_file_size`。去掉这一步，文件会一直增长，直到写满磁盘。

计数停住时，先看 `wch_fault` 和 `wch_fault_detail`。前者为 `0x20` 时，后者记录出错的 API 返回值。示例发现文件总长、读回长度或内容不符时，也会报 `0x20`，详情为 `FX_FILE_CORRUPT`（`0x08`）。开启 [TraceX](tracex.md) 后可以按顺序查看写入、卸载、挂载和读回事件。

这个示例的 TraceX 对象表固定用 6 项。反复挂载时，FileX 会复用同一个文件对象。对象表留有多余空槽时，上游 ThreadX 可能把同一地址登记两次。旧构建目录若缓存了 16 项，运行 `cmake --preset single-filex-v317 -DWCH_TRACE=ON -UWCH_TRACE_OBJECTS`，清除这一项缓存后重新构建。

## 移植到自己的工程

1. 参考 [filex.cmake](../cmake/single/filex.cmake)，把 [FileX 官方源码](https://github.com/eclipse-threadx/filex/tree/v6.5.2.202603_rel)的 `common/src` 编成静态库，加入 `common/inc` 和 `ports/generic/inc` 头文件路径。RAM 盘驱动 `_fx_ram_driver` 已在 `common/src/fx_ram_driver.c` 中实现。
2. 给库和应用都定义 `FX_INCLUDE_USER_DEFINE_FILE`，共用 [fx_user.h](../configs/single/fx_user.h)。这里把 `FX_MAX_SECTOR_CACHE` 设为 4，对应 4 个 512 字节扇区。这个宏会改变 `FX_MEDIA` 的大小，改完要一起重编。
3. 在 `tx_application_define()` 中调用一次 `fx_system_initialize()`。按[官方示例](https://github.com/eclipse-threadx/filex/blob/v6.5.2.202603_rel/samples/demo_filex.c)在线程里格式化和挂载。把 `ram_disk` 作为驱动参数传入，另用 `cache` 做扇区缓存。两块内存不能重叠，卸载后也要保留 `ram_disk` 才能读回原文件。
