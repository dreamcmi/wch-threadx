<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH585 的 USBFS 设备口和 CH585、CH587 共用的 USBHS 引脚与时钟。 -->

# CH585M-R1 的 USB 设备口

[单核 USBX 构建](../../../cmake/single/usbx.cmake)只编译所选端口的文件。USBX 镜像使用 32 MHz 外部晶振，经 PLL 将系统时钟设为 78 MHz。板级回调核对时钟后切换引脚，控制器驱动准备好 EP0 后再使能中断和上拉。

| 接口 | D− / D+ | 入口 | 用途 |
| --- | --- | --- | --- |
| P1 全速 | PB10 / PB11 | [usbfs.c](usbfs.c) 的 `wch_usbfs_clock_init()` | 使能 `RB_PIN_USB_EN`，不强制上拉 D+ |
| P4 高速 | PB12 / PB13 | [usbhs.c](usbhs.c) 的 `wch_usbhs_clock_init()` | 先开启 USBHS PHY 的独立 PLL，再使能 `RB_PIN_USB2_EN` |

接线和供电见 [CDC ACM 回显示例](../../../examples/USBX/Device/CdcAcmEcho/README.md#ch585m)。两种镜像都用 [TMR2](../../../soc/ch5xx/README.md) 检测整包后的空闲间隔。

## CH587 高速口

CH587D、CH587F、CH587M 和 CH587W 也用 [usbhs.c](usbhs.c)，D− 接 PB12，D+ 接 PB13。用 `-DWCH_USBX_PORT=HS` 选择高速口。32 MHz 外部晶振经 PLL 提供 80 MHz 系统时钟，USBHS PHY 单独开 PLL。`USB2_DEVICE_IRQHandler` 对应 37 号中断，不占用 TMR2。

P4 是 CH585M-R1 的板载接口编号，其他开发板按 PB12、PB13 核对接线。[CH587、CH586 数据手册](https://file.wch.cn/download/file?id=581)的型号表列出了各封装的接口，CH586 只有全速 USB。
