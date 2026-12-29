<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH592F 的 USBFS 设备口、引脚与时钟。 -->

# CH592F 全速 USB 设备口

CH592F 的 PB10 接 D−，PB11 接 D+。运行 [CDC ACM 回显示例](../../../examples/USBX/Device/CdcAcmEcho/README.md#ch592f)时，须将这对数据线接到电脑。只连 WCH-LinkE 调试口，电脑无法枚举 CH592F 的 USB 设备。

USBX 镜像使用 32 MHz 外部晶振，经 PLL 倍频和分频后系统时钟为 60 MHz。[usbfs.c](usbfs.c) 的 `wch_usbfs_clock_init()` 核对时钟配置，将 USB 中断优先级设为 0。它在 `R16_PIN_ANALOG_IE` 中置位 `RB_PIN_USB_IE`、清除 `RB_PIN_USB_DP_PU`，让 [USBFS 驱动](../../../ports/usbx/usbfs/README.md)在 EP0 就绪后通过 `RB_UC_DEV_PU_EN` 上拉 D+。

USB 和 [TMR2](../../../soc/single/usb_gap_tmr.c) 中断都走 [ThreadX 统一入口](../../../soc/single/vectors.S)。USBFS 独占 TMR2 检测整包后的空闲间隔，ThreadX 默认用 SysTick 计时。
