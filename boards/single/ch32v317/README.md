<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32V317WCU6 以太网和高速 USB 板级接入。 -->

# CH32V317WCU6 评估板

## USBHS 高速设备

[usbhs.c](usbhs.c) 根据 CH32V307EVT-3.22 的 `USB/USBHS/DEVICE/SimulateCDC` 设置 USBHS 时钟和中断优先级。评估板的 8 MHz HSE 经二分频为片内 PHY 的独立 PLL 提供 4 MHz 参考时钟。示例使用 144 MHz 系统时钟。

使用 **P4** 上的 PB6（DM）与 PB7（DP）。P6 连接另一个全速控制器，WCH-Link 的调试串口也独立于 USBHS。接线和操作见 [USBX 高速虚拟串口](../../../examples/single/README.md#usbx-高速虚拟串口)。

## 内置 10/100M PHY

使用带 8 MHz 外部晶振的开发板，从片内 PHY 对应的 RJ45 口直连电脑，网卡保持自动协商。原厂 CH32V317W 评估板原理图中该网口为 P2，无需外接 PHY 或另接 50 MHz 时钟。构建、烧录和回显见 [single-netx-v317](../../../examples/single/README.md#netx-duo-直连回显)。

[ethernet.c](ethernet.c) 按 [CH32V307EVT-3.22](https://www.wch.cn/downloads/CH32V307EVT_ZIP.html) 中 `EVT/EXAM/ETH/MAC_RAW/ETH_Driver/eth_driver_CH32V317.c` 和 `eth_driver.h` 配置片内 RMII。引脚与通用外置 RMII 接法不同，应用应避免重复占用。

| 方向与模式 | 信号 |
| --- | --- |
| 50 MHz 复用推挽 | PD8 MDIO，PE15 MDC，PE8 TXEN，PE11 TXD0，PE10 TXD1，PE12 REFCLK |
| 浮空输入 | PE9 CRSDV，PE14 RXD0，PE13 RXD1 |

- `wch_eth_init()` 使用 HCLK 96 MHz、MDC 分频 42。PREDIV2 取 1，PLL3 将 8 MHz 倍频至 100 MHz。锁定后至少等 300 µs 再复位 MAC，复位地址 1 的 PHY 后至少等 1 ms，再设置中继模式及 RMII 收发时钟。短等待不改写 SysTick。
- `wch_eth_link()` 每 10 ms 维护极性、掉电唤醒和百兆信号有效性，每秒查询基本状态。协商成功后按 BCR 设置速率和双工。约 1.22 s 的掉电时间分多次轮询完成。链路断开时 `wch_eth_stop()` 复位 MAC，由[ETH 端口](../../../ports/netxduo/eth/README.md)重建描述符。请勿在其他线程或中断并发访问 PHY 页寄存器。
- [`wch_eth_phy_read()`](../../../soc/single/ch32v30x/ethernet_common.c) 单独返回读事务结果。仅在读取成功时才按 `PHY_ANLPAR` 为零处理固定速率对端。MDIO 忙、读超时或全 1 无应答时停止本轮操作，重新初始化时先切回第 0 页。
- 接通后可在电脑查看协商速率。板端 `ETH->MACCR` 位 14 为 1 表示百兆，位 11 为 1 表示全双工。链路速率和应用层回显吞吐量分别计量。

## 调试时无法重新协商

用 WCH-LinkE 2.23 重新连接运行中的目标时，OpenOCD 可能改变系统时钟并关闭 HSE，导致 PLL3 无法再次锁定。若只在调试时出现此现象，先保存现场并核对 `RCC->CTLR` 的 HSERDY 和 PLL3RDY，再在同一连接中执行 `reset halt`、`resume`。后续采样仅用 `halt` 和 `resume`，避免反复连接。也可在调试器断开后复位，直接从网口验证回显。
