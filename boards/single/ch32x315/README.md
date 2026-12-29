<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32X315MCU6 评估板 P1 的 USBHS 时钟与中断。 -->

# CH32X315MCU6 高速 USB 设备口

[单核构建脚本](../../../tools/single/prepare.py)为 USBX 选择 20 MHz 外部晶振。USBHS PLL 输出 480 MHz，二分频后内核和 HCLK 均为 240 MHz。

[usbhs.c](usbhs.c) 中的 `wch_usbhs_clock_init()` 确认晶振和 PLL 就绪后，开启 UTMI 和 USBHS 总线时钟，设置中断优先级。[向量表](../../../soc/single/vectors.S)通过 `WCH_THREADX_IRQ` 绑定 USBHS 中断 55。驱动准备好 EP0 后才开放中断。

接线和运行方法见 [P1 高速 CDC ACM 回显](../../../examples/USBX/Device/CdcAcmEcho/README.md#ch32x315mcu6)。
