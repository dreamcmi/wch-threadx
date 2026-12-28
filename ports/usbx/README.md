<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX 设备栈与控制器端口分工。 -->

# USBX 端口

[USBHS](usbhs/README.md) 和 [USBFS](usbfs/README.md) 分别将 WCH 高速和全速设备控制器接入 Eclipse ThreadX USBX。[CH32H417QEU6](../../boards/dual/README.md) 的 P1 与 [CH32V317WCU6](../../boards/single/ch32v317/README.md) 的 P6 共用全速驱动。H417 P2 与 V317 P4 共用高速设备的 USBX 请求处理和控制线程，各自操作不同的 DMA 和端点寄存器。适配范围、实测结果和移植方法见 [docs/usbx.md](../../docs/usbx.md)。

| 入口 | 职责 |
| --- | --- |
| [共用构建](../../cmake/usbx.cmake)、[H417](../../cmake/dual/usbx.cmake)、[V317](../../cmake/single/usbx.cmake) | 从[锁定版本](../../manifests/versions.cmake)构建设备栈，复用官方 Generic 处理器端口和 ThreadX 中断保护 |
| [H417 配置](../../configs/dual/ux_user.h)、[V317 配置](../../configs/single/ux_user.h) | 配置设备栈容量、端点缓冲归属和 CDC ACM 零拷贝选项 |
| [H417 P1](../../soc/dual/usbfs_irq.S)、[H417 P2](../../soc/dual/usbhs_irq.S)、[V317](../../soc/single/vectors.S) | H417 绑定所选设备口和 TIM6，V317 按所选控制器绑定 USBHS、USBFS |
| [回显示例](../../examples/usbx/README.md) | 提供回显线程、设备描述符和 USBX 内存池，按预设编入 CDC ACM 或 WinUSB 类 |

单口可选 CDC ACM 或 WinUSB。[V317 双口预设](../../cmake/single/README.md#usbx-设备)共用一个 ThreadX 内核，P4 WinUSB 和 P6 CDC ACM 各自使用一套 USBX 设备栈、内存池和回显线程。接线、构建和电脑端操作见 [H417 P1](../../examples/dual/README.md#usbx-全速设备)、[H417 P2](../../examples/dual/README.md#usbx-高速设备)和 [V317 示例](../../examples/single/README.md#usbx-高速虚拟串口)。当前范围限于设备模式。
