<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32V307 片内存储以及 CH32V307 和 CH32V317 的以太网配置。 -->

# CH32V30x 芯片层

## CH32V307RC 内部 Flash

[internal_nor.h](internal_nor.h) 声明分区内偏移接口，物理起点和大小由[板级文件](../../../boards/single/ch32v307/storage.c)传入。分区在前 128 KiB 程序区之后，最大 32 KiB。[internal_nor.c](internal_nor.c) 检查镜像边界、容量字、零等待区配置、时钟和写保护，使用 CH32V307EVT-3.22 的 `ch32v30x_flash.c` 擦除 4 KiB 块、写入半字或 256 B 快速页。

擦除后物理半字读出 `0xE339`，数据区按字异或 `0x1CC61CC6`，让 [LevelX](../../../ports/levelx/README.md) 读到全 1。每块开头的 512 B 用来追加 8 B 记录，保存块头、空闲位图和七个扇区映射。首次访问时重建块头，后续从 384 B 静态缓存读取。挂载时清空缓存，擦除或写入异常时使对应缓存失效。

新建卷的常用记录只编程首个半字，保存编号、短值和零位计数。映射项编码 2 位状态和 5 位扇区号。超出范围的值仍使用完整记录，先写编号和值，最后写编号反码。每次都用新槽，回收前不复用未提交的槽。检测到旧卷时沿用完整记录，旧版驱动不能读取含紧凑记录的新卷。

## 以太网

- [ethernet.h](ethernet.h) 引入原厂 ETH 定义，声明 `wch_eth_*` 接口，并为 [NetX Duo ETH 端口](../../../ports/netxduo/eth/README.md) 选择发送槽数、接收递交方式、校验和能力、链路速率和 PHY 中断。V307 的 0x10 修订版在接收缓冲区不可用时需要额外恢复描述符。
- [ethernet_common.c](ethernet_common.c) 按原厂字节序读取出厂 MAC，复位 DMA，按 96 MHz HCLK 配置管理接口分频、帧格式和地址过滤。仅 V307 打开 10BASE-T 内部上拉。
- `wch_eth_phy_read()` 在一次 MDIO 读事务内检查忙位，沿用 EVT 的 `PHY_READ_TO` 轮询上限。读成功才更新输出值，调用方可以区分合法零值与读取超时。
- [vectors.S](../vectors.S) 仅在启用 `WCH_NETX` 时把 ETH IRQ77 绑定到 `wch_eth_isr()`。

板级文件实现 `wch_eth_init()`、`wch_eth_link()` 和 `wch_eth_stop()`，分别见 [V307](../../../boards/single/ch32v307/README.md) 和 [V317](../../../boards/single/ch32v317/README.md)。[单核构建](../../../cmake/single/README.md) 按目标选择对应实现。
