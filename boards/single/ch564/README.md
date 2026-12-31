<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH564 USBHS 设备口的时钟、接线和构建。 -->

# CH564 高速 USB 设备口

[usbhs.c](usbhs.c) 的 `wch_usbhs_clock_init()` 检查系统启动时配置的 USB PLL，保持 USB 和 UTMI 时钟运行，并设置设备中断优先级。设备中断为 `USBHS_DEV_IRQn`（34），与主机中断分开。端点收发复用 [USBHS 突发 DMA 驱动](../../../ports/usbx/usbhs/usbhs_burst_dma.c)，[寄存器映射](../../../ports/usbx/usbhs/usbhs_regs_ch564.h)按 CH564MRS-1.0.0 的 `ch564.h`、`ch564_usb.h` 核对。

## 时钟和接线

两种接法都给 USB PLL 提供 20 MHz 输入。倍频 24 得到 480 MHz，四分频后给内核提供 120 MHz。

- CH564Q、CH564F 和 CH564L 使用 **25 MHz 外部晶振**。原厂 `system_ch564.c` 的 `SYSCLK_FREQ_120MHz_HSE` 取以太网 PLL 的 20 MHz 输出。即使不接网线，也要保留以太网 PLL 的供电。
- CH564C 使用 **20 MHz 外部晶振**，XI、XO 分别是 5、6 脚，UDM、UDP 分别是 8、9 脚。该型号没有以太网模块，[构建脚本](../../../tools/single/prepare.py)在生成的 `clock.c` 中跳过以太网 PHY 初始化，直接用 HSE 驱动 USB PLL。使用其他频率晶振的板子需要先调整时钟源、倍频和时钟检查。

设备口 D− 接 UDM，D+ 接 UDP。各封装脚号、供电和时钟树见 [CH564 数据手册](https://www.wch.cn/downloads/CH564DS0_PDF.html)第 1.3、1.4.16 和第 2 章。使用 Type-C 插座时需由板上电路完成受电端识别。示例不处理 USB PD 协商。

## 构建

以 [IsoLoopback](../../../examples/USBX/Device/IsoLoopback/README.md) 为例，在仓库根目录执行。

```powershell
cmake --preset single-release -B build/examples/ch564q-iso -DWCH_TARGET=ch564q -DWCH_USBX_PORT=HS -DWCH_EXAMPLE=USBX/Device/IsoLoopback
cmake --build build/examples/ch564q-iso
```

将 `WCH_EXAMPLE` 换成 `USBX/Device/Audio` 或 `USBX/Device/Video` 时，分别使用新的构建目录。启动后应核对主机实际协商的速率并检查回显或音视频流。当前未做实板验证。
