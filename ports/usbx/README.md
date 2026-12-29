<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX 设备栈与控制器端口分工。 -->

# USBX 端口

[共用构建脚本](../../cmake/usbx.cmake)按芯片和所选端口确定控制器 IP。每个镜像只编译表中的一份设备控制器驱动（DCD）。同一 IP 共用端点收发和取消流程。时钟、中断向量和 DMA 内存布局由板级与芯片层配置。

| 控制器 IP | 已适配芯片与端口 | 源文件 |
| --- | --- | --- |
| [USBHS 突发 DMA](usbhs/README.md#h417-p2-突发传输) | CH32H417QEU6 P2、CH32X315MCU6 P1、CH585M P4 | [usbhs_burst_dma.c](usbhs/usbhs_burst_dma.c) |
| [USBHS 乒乓 DMA](usbhs/README.md#v317-p4-双缓冲传输) | CH32V317WCU6 P4 | [usbhs_pingpong_dma.c](usbhs/usbhs_pingpong_dma.c) |
| [USBFS 逐包 DMA](usbfs/README.md) | CH32H417QEU6 P1、CH32V317WCU6 P6、CH585M P1、CH592F | [usbfs_packet_dma.c](usbfs/usbfs_packet_dma.c) |

板级代码和示例按端口选择 [wch_usbfs.h](usbfs/wch_usbfs.h) 或 [wch_usbhs.h](usbhs/wch_usbhs.h)。文件名中的 `packet_dma` 表示逐包重装 DMA 地址，`pingpong_dma` 表示交替使用两组 DMA 地址，`burst_dma` 表示突发传输。

## 共用 DCD 代码

各驱动在自己的 `.c` 文件里定义端点表和硬件操作，再引入下列内部头文件。每个镜像只有一份端点表和一个控制线程。

| 内部文件 | 用途 |
| --- | --- |
| [dcd_state.h](dcd_state.h) | EP0 缓冲、总线状态、事件组和控制线程栈 |
| [dcd_transfer.h](dcd_transfer.h) | 分派 USBX 命令，管理端点、同步传输、取消和超时 |
| [dcd_control.h](dcd_control.h) | 处理 EP0 控制传输，由控制线程响应复位、SETUP、挂起和恢复事件 |
| [dcd_requests.h](dcd_requests.h) | 校验标准请求，处理接口和端点状态查询、重复选择接口或配置等情况 |

USBFS 拒绝设备限定符和另一速度配置请求，USBHS 按协商速率选择描述符。

## 构建与接入

| 入口 | 职责 |
| --- | --- |
| [共用构建](../../cmake/usbx.cmake)、[H417](../../cmake/dual/usbx.cmake)、[单核](../../cmake/single/usbx.cmake) | 从[锁定版本](../../manifests/versions.cmake)构建设备栈，复用官方 Generic 处理器端口和 ThreadX 中断保护 |
| [H417 配置](../../configs/dual/ux_user.h)、[单核配置](../../configs/single/ux_user.h) | 引入[共用设备配置](../../configs/ux_device_common.h)，再按芯片设置控制线程栈和 DMA 内存区域 |
| [H417 P1](../../soc/dual/usbfs_irq.S)、[H417 P2](../../soc/dual/usbhs_irq.S)、[单核向量](../../soc/single/vectors.S) | H417 绑定所选设备口和 TIM6。V317 绑定 USBHS 或 USBFS，P4 高速 CDC ACM 回显默认另用 TIM2。X315 绑定 USBHS 和 TIM2。CH585M 绑定 USBFS 或 USBHS，CH592F 绑定 USBFS，两者都用 [TMR2](../../soc/single/usb_gap_tmr.c) |
| [USBX 示例](../../examples/USBX/README.md) | 提供设备线程、描述符和 USBX 内存池，按所选示例编入设备类 |

每个镜像使用一个控制器。接线、构建和电脑端操作见 [H417 P1](../../docs/usbx.md#h417-p1-全速设备)、[H417 P2](../../docs/usbx.md#h417-p2-高速设备)、[V317](../../docs/usbx.md#v317-移植步骤)、[X315](../../docs/usbx.md#x315-p1-高速-cdc-acm)、[CH585M](../../docs/usbx.md#ch585m-全速和高速-cdc-acm) 和 [CH592F](../../examples/USBX/Device/CdcAcmEcho/README.md#ch592f)。复合设备在同一个高速口提供多个接口。当前范围限于设备模式。
