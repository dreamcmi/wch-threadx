<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32V307 和 CH32V317 的 ETH 寄存器、芯片配置和修订版差异。 -->

# CH32V30x 以太网芯片层

- [ethernet.h](ethernet.h) 引入原厂 ETH 定义，声明 `wch_eth_*` 接口，并为 [NetX Duo ETH 端口](../../../ports/netxduo/eth/README.md) 选择发送槽数、接收递交方式、校验和能力、链路速率和 PHY 中断。V307 的 0x10 修订版在接收缓冲区不可用时需要额外恢复描述符。
- [ethernet_common.c](ethernet_common.c) 按原厂字节序读取出厂 MAC，复位 DMA，按 96 MHz HCLK 配置管理接口分频、帧格式和地址过滤。仅 V307 打开 10BASE-T 内部上拉。
- `wch_eth_phy_read()` 在一次 MDIO 读事务内检查忙位，沿用 EVT 的 `PHY_READ_TO` 轮询上限。读成功才更新输出值，调用方可以区分合法零值与读取超时。
- [vectors.S](../vectors.S) 仅在启用 `WCH_NETX` 时把 ETH IRQ77 绑定到 `wch_eth_isr()`。

板级文件实现 `wch_eth_init()`、`wch_eth_link()` 和 `wch_eth_stop()`，分别见 [V307](../../../boards/single/ch32v307/README.md) 和 [V317](../../../boards/single/ch32v317/README.md)。[单核构建](../../../cmake/single/README.md) 按目标选择对应实现。
