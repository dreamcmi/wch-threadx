<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32V205 高速 USB 设备口的引脚、时钟和中断。 -->

# CH32V205 高速 USB 设备口

CH32V205CCT6、RCT6、VCT6 的高速口用 **PB7 接 D−，PB6 接 D+**。全速和高速口用不同的引脚，构建时用 `-DWCH_USBX_PORT=HS` 选高速口。同一 SDK 下的 CH32V203CCT6 没有 USBHS，见[数据手册的型号资源表](https://file.wch.cn/download/file?id=531)。全速口见 [USBFS 板级说明](../usbfs/README.md)。

[usbhs.c](usbhs.c) 中的 `wch_usbhs_clock_init()` 检查 8 MHz 外部晶振，给 USBHS 独立的 PLL 选择 8 MHz 参考时钟，等锁定后再开总线时钟。系统 PLL 保持 [单核构建](../../../cmake/single/usbx.cmake)设定的 192 MHz。驱动配置好 EP0 后使能 `USBHS_IRQn`，由[统一入口](../../../soc/common/vectors.S)处理 69 号中断。
