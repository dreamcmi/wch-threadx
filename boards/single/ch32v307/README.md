<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32V307VCT6 内置 10M 以太网板级接入。 -->

# CH32V307VCT6 内置 10BASE-T

仅在 `single-netx` 示例中使用。开发板需要 **8 MHz 外部晶振**，网线接内置 10M PHY 对应的 RJ45 口。时钟和协商流程依据沁恒 `CH32V307EVT-3.22` 的 `EVT/EXAM/ETH/MAC_RAW/` 下的 `User/system_ch32v30x.c`、`ETH_Driver/eth_driver_10M.c` 与 `eth_driver.h`。CH32V317 内置百兆 PHY 的接法和初始化流程不同。

- [ethernet.h](../../../soc/single/ch32v30x/ethernet.h) 声明板级接口。网络驱动串行调用，禁止从中断中同时读写 PHY。
- `wch_eth_phy_read()` 单独返回读事务结果。协商寄存器可以为零，MDIO 忙、读超时或全 1 无应答时，驱动停止本轮协商并重新初始化，避免用无效数据改写线对、极性或双工设置。
- [公共 MAC 层](../../../soc/single/ch32v30x/ethernet_common.c) 通过 `wch_eth_mac()` 读出出厂地址。[ethernet.c](ethernet.c) 中的 `wch_eth_init()` 配置 PLL3、MAC 和内置 PHY。HCLK 为 96 MHz，PHY 使用独立的 60 MHz 时钟（8 MHz ÷ 2 × 15）。本示例占用 PLL3 和 PREDIV2，外接其他外设时需核对时钟冲突。

驱动约每 10 ms 调用一次 `wch_eth_link()`，完成线对检测、极性切换和双工设置。断线后由 `wch_eth_stop()` 复位 MAC 并关闭片内 PHY，驱动至少等 500 ms 再启动协商。时序使用现有 1 kHz 节拍，不另占定时器。使用 SysTick 时，内核启动后禁止调用原厂 `Delay_Init`、`Delay_Us` 和 `Delay_Ms`。

接线、无效出厂 MAC 的处理和 IP 地址见[直连回显示例](../../../examples/single/README.md#netx-duo-直连回显)。这里只配置 V307 的片内 10M PHY。

链路建立后先按原厂流程检查接收极性，收到正确单播帧后恢复地址过滤。描述符、中断和数据包所有权由 [NetX Duo 驱动](../../../ports/netxduo/eth/netx_driver.c) 管理。FIFO 异常需要复位时，板级返回 `-1`，由驱动重建描述符。
