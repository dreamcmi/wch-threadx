<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX 设备栈与控制器端口分工。 -->

# USBX 端口

[USBHS](usbhs/README.md) 连接 WCH 高速 USB 设备控制器与 Eclipse ThreadX USBX。当前验证目标为 CH32V317WCU6。共享驱动按控制器 IP 组织，板上的插座、时钟源和引脚由[板级代码](../../boards/single/ch32v317/README.md)说明。

| 入口 | 职责 |
| --- | --- |
| [usbx.cmake](../../cmake/single/usbx.cmake) | 从[锁定版本](../../manifests/versions.cmake)构建设备栈，复用官方 Generic 处理器端口和 ThreadX 中断保护 |
| [ux_user.h](../../configs/single/ux_user.h) | 配置设备栈容量、端点缓冲归属和 CDC ACM 零拷贝选项 |
| [vectors.S](../../soc/single/vectors.S) | 为 USBX 镜像绑定 USBHS 中断 |
| [usbx.c](../../examples/single/usbx.c) | 选择官方 CDC ACM 类或厂商自定义批量接口，提供设备描述符、USBX 内存池和回显线程 |

[接线、构建和电脑端操作](../../examples/single/README.md#usbx-高速虚拟串口)随示例维护。当前范围限于设备模式。USBFS 是独立控制器，不能复用 USBHS 的寄存器操作。
