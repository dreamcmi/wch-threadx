<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32V307RCT6 开发板的存储器和 CH32V307VCT6 的内置 10M 以太网。 -->

# CH32V307 板级外设

## CH32V307RCT6 开发板的 Flash 接线

[storage_pins.h](storage_pins.h) 配置片选、SPI1 引脚和分频。[spi_bus.c](spi_bus.c) 负责 SPI1 和 DMA 初始化及收发。开发板上的 W25Q16 接线如下。

| 信号 | CS | SCK | MISO | MOSI |
| --- | --- | --- | --- | --- |
| 引脚 | PA2 | PA5 | PA6 | PA7 |

[storage.h](storage.h) 向应用提供 `wch_board_nor`，由 [storage.c](storage.c) 选择片内或片外驱动并划定[分区](../../../docs/levelx.md#分区和容量)。换板时把引脚、时钟和 DMA 配置留在总线文件里。更换器件先核对[型号表](../../../ports/storage/spi_nor_id.h)，当前只接受 JEDEC `EF 40 15`。

SPI1 使用模式 3，默认 PCLK2 二分频，96 MHz 下 SCK 配置为 48 MHz。布线较长可将板级宏 `WCH_SPI_DIVIDER` 改为 4。短命令用轮询，数据段从 24 B 起使用 DMA1 的通道 2 和 3，等待两路完成才释放缓冲区。独占这两个通道和 SPI1，PA2 不能复用为 USART2_TX。

## CH32V307VCT6 内置 10BASE-T

仅在 `single-netx` 示例中使用。开发板需要 **8 MHz 外部晶振**，网线接内置 10M PHY 对应的 RJ45 口。时钟和协商流程依据沁恒 `CH32V307EVT-3.22` 的 `EVT/EXAM/ETH/MAC_RAW/` 下的 `User/system_ch32v30x.c`、`ETH_Driver/eth_driver_10M.c` 与 `eth_driver.h`。CH32V317 内置百兆 PHY 的接法和初始化流程不同。

- [ethernet.h](../../../soc/single/ch32v30x/ethernet.h) 声明板级接口。网络驱动串行调用，禁止从中断中同时读写 PHY。
- `wch_eth_phy_read()` 单独返回读事务结果。协商寄存器可以为零，MDIO 忙、读超时或全 1 无应答时，驱动停止本轮协商并重新初始化，避免用无效数据改写线对、极性或双工设置。
- [公共 MAC 层](../../../soc/single/ch32v30x/ethernet_common.c) 通过 `wch_eth_mac()` 读出出厂地址。[ethernet.c](ethernet.c) 中的 `wch_eth_init()` 配置 PLL3、MAC 和内置 PHY。HCLK 为 96 MHz，PHY 使用独立的 60 MHz 时钟（8 MHz ÷ 2 × 15）。本示例占用 PLL3 和 PREDIV2，外接其他外设时需核对时钟冲突。

驱动约每 10 ms 调用一次 `wch_eth_link()`，完成线对检测、极性切换和双工设置。断线后由 `wch_eth_stop()` 复位 MAC 并关闭片内 PHY，驱动至少等 500 ms 再启动协商。时序使用现有 1 kHz 节拍，不另占定时器。使用 SysTick 时，内核启动后禁止调用原厂 `Delay_Init`、`Delay_Us` 和 `Delay_Ms`。

接线和 IP 地址见[直连回显示例](../../../docs/netxduo.md#1-先在本仓库跑通直连回显)，无效出厂 MAC 的处理见[换板说明](../../../docs/netxduo.md#第五步适配自己板子时的注意点)。这里只配置 V307 的片内 10M PHY。

链路建立后先按原厂流程检查接收极性，收到正确单播帧后恢复地址过滤。描述符、中断和数据包所有权由 [NetX Duo 驱动](../../../ports/netxduo/eth/netx_driver.c) 管理。FIFO 异常需要复位时，板级返回 `-1`，由驱动重建描述符。
