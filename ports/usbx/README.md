<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX 设备栈与控制器端口分工。 -->

# USBX 端口

[USBHS](usbhs/README.md) 和 [USBFS](usbfs/README.md) 分别将 WCH 高速和全速设备控制器接入 Eclipse ThreadX USBX。当前实板验证目标为 CH32V317WCU6。两个控制器有各自的寄存器、DMA 和中断入口。整体适配情况、实测速率和移植方法见 [docs/usbx.md](../../docs/usbx.md)，插座、供电、时钟源和引脚见[板级说明](../../boards/single/ch32v317/README.md)。

| 入口 | 职责 |
| --- | --- |
| [usbx.cmake](../../cmake/single/usbx.cmake) | 从[锁定版本](../../manifests/versions.cmake)构建设备栈，复用官方 Generic 处理器端口和 ThreadX 中断保护 |
| [ux_user.h](../../configs/single/ux_user.h) | 配置设备栈容量、端点缓冲归属和 CDC ACM 零拷贝选项 |
| [vectors.S](../../soc/single/vectors.S) | 按所选控制器绑定 USBHS、USBFS 中断 |
| [usbx.c](../../examples/single/usbx.c) | 选择官方 CDC ACM 类或厂商自定义批量接口，提供设备描述符、USBX 内存池和回显线程 |

单口可选 CDC ACM 或 WinUSB。[双口预设](../../cmake/single/README.md#usbx-设备)共用一个 ThreadX 内核，P4 WinUSB 和 P6 CDC ACM 各自使用一套 USBX 设备栈、内存池和回显线程。[接线、构建和电脑端操作](../../examples/single/README.md#usbx-高速虚拟串口)随示例维护。当前范围限于设备模式。
