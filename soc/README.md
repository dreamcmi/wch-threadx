<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 芯片层公共实现和各系列外设适配。 -->

# 芯片支持

同一芯片的开发板共用这里的节拍、中断向量和外设适配。改晶振、引脚或上电顺序请看 [boards/](../boards/README.md)。

| 目录 | 适用型号和实现 |
| --- | --- |
| [common/](common/README.md) | [devices.json](common/devices.json) 记录单核芯片的时钟和中断配置。这里还放节拍、向量、故障入口、M/U 支持，以及跨系列共用的 TraceX 计时和 USB TIM2 操作 |
| [ch32h4/](ch32h4/README.md) | H415、H416、H417 的节拍、向量、内存保护和 AMP 通信。H417 另有以太网、随机数、片内 NOR 和 USB TIM6 计时 |
| [ch32v30x/](ch32v30x/README.md) | V307、V317 的以太网 MAC，以及 V307RC 的片内 NOR |
| [ch32v317/](ch32v317/README.md) | V317 的 USBHS 接收空闲检测，使用 TIM2 中断 44 |
| [ch32x315/](ch32x315/README.md) | X315 的 USBHS 接收空闲检测，使用 TIM2 中断 42 |
| [ch5xx/](ch5xx/README.md) | CH585M 和 CH592F 的 USBFS、CH585M 的 USBHS 共用 TMR2 |

同一型号可以用到多个目录。例如 V317 的中断向量在 `common/`，以太网在 `ch32v30x/`，USBHS 计时在 `ch32v317/`。USB 控制器的端点和 DMA 操作见 [ports/usbx/](../ports/usbx/README.md)。
