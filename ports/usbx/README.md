<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX 设备栈与控制器端口分工。 -->

# USBX 端口

[共用构建脚本](../../cmake/usbx.cmake)按芯片和所选端口确定控制器 IP。每个镜像只编译表中的一份设备控制器驱动（DCD）。同一 IP 共用端点收发和取消流程。时钟、中断向量和 DMA 内存布局由板级与芯片层配置。

| 控制器 IP | 已适配芯片与端口 | 源文件 |
| --- | --- | --- |
| [USBHS 突发 DMA](usbhs/README.md#h417-p2-突发传输) | CH32H417QEU6 P2、CH32X315MCU6 P1、CH585M P4 | [ux_dcd_wch_usbhs_burst.c](usbhs/ux_dcd_wch_usbhs_burst.c) |
| [USBHS 双缓冲 DMA](usbhs/README.md#v317-p4-双缓冲传输) | CH32V317WCU6 P4 | [ux_dcd_wch_usbhs_double_buffer.c](usbhs/ux_dcd_wch_usbhs_double_buffer.c) |
| [USBFS 单缓冲 DMA](usbfs/README.md) | CH32H417QEU6 P1、CH32V317WCU6 P6、CH585M P1 | [ux_dcd_wch_usbfs_single_buffer.c](usbfs/ux_dcd_wch_usbfs_single_buffer.c) |

三种驱动共用[标准请求处理](ux_dcd_wch_requests.h)，包括接口和端点状态查询、重复选择接口或配置时的处理。USBFS 拒绝设备限定符和另一速度配置请求。USBHS 按协商速率选择描述符。两种高速驱动还共用[请求提交、取消和控制线程](usbhs/ux_dcd_wch_common.h)。

| 入口 | 职责 |
| --- | --- |
| [共用构建](../../cmake/usbx.cmake)、[H417](../../cmake/dual/usbx.cmake)、[单核](../../cmake/single/usbx.cmake) | 从[锁定版本](../../manifests/versions.cmake)构建设备栈，复用官方 Generic 处理器端口和 ThreadX 中断保护 |
| [H417 配置](../../configs/dual/ux_user.h)、[单核配置](../../configs/single/ux_user.h) | 引入[共用设备配置](../../configs/ux_device_common.h)，再按芯片设置控制线程栈和 DMA 内存区域 |
| [H417 P1](../../soc/dual/usbfs_irq.S)、[H417 P2](../../soc/dual/usbhs_irq.S)、[单核向量](../../soc/single/vectors.S) | H417 绑定所选设备口和 TIM6，V317 绑定 USBHS 或 USBFS，P4 高速 CDC ACM 回显默认另用 TIM2，X315 绑定 USBHS 和 TIM2，CH585M 绑定 USBFS 或 USBHS 及 TMR2 |
| [USBX 示例](../../examples/USBX/README.md) | 提供设备线程、描述符和 USBX 内存池，按所选示例编入设备类 |

每个镜像使用一个控制器。接线、构建和电脑端操作见 [H417 P1](../../docs/usbx.md#h417-p1-全速设备)、[H417 P2](../../docs/usbx.md#h417-p2-高速设备)、[V317](../../docs/usbx.md#v317-移植步骤)、[X315](../../docs/usbx.md#x315-p1-高速-cdc-acm) 和 [CH585M](../../docs/usbx.md#ch585m-全速和高速-cdc-acm)。复合设备在同一个高速口提供多个接口。当前范围限于设备模式。
