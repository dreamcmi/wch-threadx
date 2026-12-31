<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32V20x 独立 USBD 全速设备口的接线、时钟与调试口复用。 -->

# CH32V20x 独立 USBD

接线前先看开发板原理图。USBD 的 D− 接 PA11，D+ 接 PA12，板与电脑共地。驱动在 EP0 就绪后接通片内 1.5 kΩ 上拉，D+ 无需另加上拉电阻。板子若把 USB 接到了 PB6、PB7，按[另一组全速口的说明](../usbfs/README.md)选择 USBHD。

## 选择接口

[目标清单](../../../manifests/targets.json)中的 `usbx_usbd` 按封装区分两种情况。

- CH32V203F6P6、F8U6、G6U6、K8T6 只有 USBD，选择全速等时示例后自动启用。
- 同时引出两组全速口的 CH32V203 和 CH32V208 默认走 USBHD。使用 PA11、PA12 时，在[等时回显示例的构建命令](../../../examples/USBX/Device/IsoLoopback/README.md#选择设备口并构建)中指定 `-DWCH_USBX_PORT=FS -DWCH_USBX_USBD=ON`。切回 PB6、PB7 时将后一个选项设为 `OFF`。

CH32V203F8P6 只有 USBHD。CH32V203CCT6 使用 V205 的控制器，按[接线和时钟](../usbfs/README.md#接线和时钟)配置。

## 晶振和复用引脚

| 型号 | 主 PLL 输入 | 需要避开的引脚 |
| --- | --- | --- |
| CH32V203F8U6 | 内部 HSI | PA11 与 PA14 共脚，PA12 与 PA13 共脚 |
| CH32V203G8R6 | 内部 HSI | PA12 与 PA13 共脚 |
| CH32V203G6U6 | 8 MHz 外部晶振 | PA11 与 PA10 共脚，勿用 PA10 接串口 |
| CH32V203RBT6、CH32V208 | 32 MHz 外部晶振经四分频 | PA11、PA12 不再用于 CAN 或其他复用功能 |
| 其余已登记的 CH32V203 USBD 型号 | 8 MHz 外部晶振 | PA11、PA12 不再用于 CAN 或其他复用功能 |

F8U6 和 G8R6 的 USBD 与调试口共脚。烧录时断开设备口 USB。回读校验后断开调试线，再接 USBD 并按复位。初始化线程等待 5 秒后释放调试引脚。再次下载前拔下 USBD，接回调试线，按复位后在这 5 秒内连接。使用内部 HSI 的板子需在实际供电和温度范围内检查枚举和连续收发。

## 时钟和中断

[usbfs.c](usbfs.c) 中的 `wch_usbfs_clock_init()` 检查 96 MHz 主 PLL，二分频得到 48 MHz，再打开 APB1 上的 USBD 时钟。全速设备口使用 [CH32V20xEVT-2.52](https://www.wch.cn/downloads/CH32V20xEVT_ZIP.html) 的 `USB/USBD/CH372` 时钟配置。

[中断入口](../../../soc/common/vectors.S)将高优先级的 `USB_HP_CAN1_TX_IRQHandler`（35）和低优先级的 `USB_LP_CAN1_RX0_IRQHandler`（36）都交给 `wch_usbfs_isr()`。两路向量和 512 字节分组存储器都与 CAN1 共享，本示例运行时请勿启用 CAN1。

引脚见 [CH32V203 数据手册](https://www.wch.cn/downloads/CH32V203DS0_PDF.html)和 [CH32V208 数据手册](https://www.wch.cn/downloads/CH32V208DS0_PDF.html)第 3 章。等时双缓冲和内部上拉见[系列应用手册](https://file.wch.cn/download/file?id=371)第 21 章和第 33 章。
