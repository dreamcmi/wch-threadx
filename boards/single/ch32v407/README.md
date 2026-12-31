<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32V407、CH32V467 的 USBHS 接口选择和时钟。 -->

# CH32V407、CH32V467 高速 USB 设备口

构建时选 `-DWCH_USBX_PORT=HS`，每个镜像只启用一个控制器。按接线选下面的配置，换口后要重新生成并编译工程。

| 控制器 | CMake 配置 | D− / D+ | 中断 |
| --- | --- | --- | --- |
| USBHS1 | `-DWCH_USBX_HS2=OFF`（默认） | PA11 / PA12 | `USBHS1_IRQHandler`，83 |
| USBHS2 | `-DWCH_USBX_HS2=ON` | PB6 / PB7 | `USBHS2_IRQHandler`，85 |

**CH32V407RET6、CH32V467RET6 只能用 USBHS1**。这两款封装虽然引出 PB6、PB7，但没有 USBHS2 功能，见[数据手册第 2 章引脚表注 12](https://file.wch.cn/download/file?id=558)。

两路控制器共用 USBHS PLL，分别有自己的 UTMI 时钟、DMA 寄存器和中断。[usbhs.c](usbhs.c) 中的 `wch_usbhs_clock_init()` 检查 25 MHz 外部晶振，按需启动 USBHS PLL，只打开所选控制器的 UTMI 和总线时钟。系统用主 PLL，HCLK 为 200 MHz。[USBHS 驱动](../../../ports/usbx/usbhs/README.md)准备好 EP0 后使能对应中断。
