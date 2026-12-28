<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 与板型及文件系统无关的存储器接口和器件协议。 -->

# 存储器接口

本目录只使用标准 C 头文件。应用可以直接读写 SPI NOR，也可以把 NOR 分区交给 [LevelX](../levelx/README.md)。引脚、外设寄存器、等待方式和物理分区由板级文件负责。

| 文件 | 用途 |
| --- | --- |
| [nor.h](nor.h) | `WCH_NOR_DRIVER` 指定物理分区、逻辑扇区数和四个同步回调 |
| [spi_nor.h](spi_nor.h)、[spi_nor.c](spi_nor.c) | SPI 总线约定、状态轮询、跨页编程、擦除和读回校验 |
| [spi_nor_id.h](spi_nor_id.h) | `wch_spi_nor_identify()` 按完整 24 位 JEDEC ID 查询容量、页和扇区大小，未知型号返回空指针 |

## 换板接线

1. 在新板目录实现 [SPI 回调](spi_nor.h)。`transfer` 从命令开始到数据结束保持片选有效，成功和失败时都要停止 DMA、释放片选。按总线速度选择短轮询次数，长等待交给 `wait_ms`。参考 [SPI1 实现](../../boards/single/ch32v307/spi_bus.c)。
2. 用 [板级分区表](../../boards/single/ch32v307/storage.c) 绑定 `init/read/program/erase`。只有初始化接收物理起点和总字节数，读写和擦除都使用分区内偏移。初始化失败或越界请求不得修改介质。分区对齐、可用扇区数和保留空间见 [LevelX 布局](../levelx/README.md#分区布局)。
3. 替换兼容 Flash 时，先核对读指令 `03h` 的最高频率、三字节地址、`02h` 页编程、`20h` 擦除、保护位、忙位和最长等待时间，再登记型号。当前单页上限 256 B，擦除块 4 KiB。命令集不同的器件另写驱动，保持 [nor.h](nor.h) 接口。

每个物理驱动同一时间只能绑定一个分区，由同一工作线程串行调用。挂载期间不能用同一驱动重新初始化另一个分区，也不能绕过文件系统直接写入已挂载的卷。
