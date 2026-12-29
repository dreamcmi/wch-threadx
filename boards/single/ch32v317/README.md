<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32V317WCU6 以太网、USBHS 和 USBFS 板级接入。 -->

# CH32V317WCU6 评估板

## USBHS 高速设备

**P4** 连接 PB6（DM）和 PB7（DP）。[usbhs.c](usbhs.c) 根据 CH32V307EVT-3.22 的 `USB/USBHS/DEVICE/SimulateCDC` 初始化高速控制器时钟并设置中断优先级。WCH-Link 的调试串口独立于这两个 USB 口。

## USBFS 全速设备

**P6** 连接 PA11（DM）和 PA12（DP）。[usbfs.c](usbfs.c) 为独立的全速控制器开启 AHB 时钟并设置中断优先级。两口共用 [usb_phy.h](usb_phy.h) 中的时钟配置。8 MHz HSE 经二分频为高速 PHY 的 PLL 提供 4 MHz 参考时钟，USBFS 从该 PLL 取得 48 MHz。USBX 示例的系统时钟为 144 MHz，按[构建预设](../../../cmake/single/README.md#usbx-设备)选择 P4 或 P6。

调试时，建议在同一个 WCH OpenOCD 会话内复位、运行和暂停。实测在程序运行中重新连接 WCH-LinkE 调试会话后，HSE 和 USB PHY PLL 的使能位可能已清零。此时只执行 `resume` 可能无法恢复通信，即使 Windows 仍显示原设备。关闭主机端句柄，复位运行固件使板级时钟重新初始化，等待所选端口重新枚举后再打开。

## 双口供电

[CH32V307EVT-3.22](https://www.wch.cn/downloads/CH32V307EVT_ZIP.html) 中的 `CH32V30xSCH.pdf` 第 13 页显示，**P4 和 P6 的 VBUS 直接连在同一条 5 V 电源网上**。开关 S3 控制板上稳压器的供电，无法隔离两口 VBUS。接两根 USB 线前先核对实物与供电方案，确保两路上游电源已隔离，避免反向供电。接线和操作见 [USBX 回显示例](../../../docs/usbx.md#v317-移植步骤)。

## 内置 10/100M PHY

使用带 8 MHz 外部晶振的开发板，从片内 PHY 对应的 RJ45 口直连电脑，网卡保持自动协商。原厂 CH32V317W 评估板原理图中该网口为 P2，无需外接 PHY 或另接 50 MHz 时钟。构建、烧录和回显见 [single-netx-v317](../../../docs/netxduo.md#1-先在本仓库跑通直连回显)。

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
