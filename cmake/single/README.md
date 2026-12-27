<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 单核构建入口和镜像选择。 -->

# 单核构建

[target.cmake](target.cmake) 与 [user-mode.cmake](user-mode.cmake) 检查 `WCH_TIM`、整数模式以及按内核硬件能力划分的 `WCH_USER_MODE` / `WCH_PMP` / `WCH_USER_CODE_SIZE` / `WCH_USER_DATA_SIZE`（默认均关闭），调用 [prepare.py](../../tools/single/prepare.py) 生成启动文件、核级能力头与链接脚本，登记增量构建需要跟踪的原厂文件。

[images.cmake](images.cmake) 使用 `single_evt` 编译启动汇编和时钟代码，按 `-DWCH_EXAMPLE=<auto|basic|timer|queue|user_mode|netx|usbx>` 选择示例。默认 `auto` 在纯 M 态选 [basic.c](../../examples/single/basic.c)，开启 `WCH_USER_MODE` 时选 [user_mode.c](../../examples/single/user_mode.c)。

选芯片时使用 `-DWCH_TARGET=完整小写料号`，每个料号和配置各用一个目录。调试版仍保留符号，8 KiB RAM 及以下同时启用 `-Os`。

## NetX Duo 网络

[netx.cmake](netx.cmake) 为纯 M 态 [NetX Duo 示例](../../examples/single/netx.c) 装配 IPv4 协议栈、[ETH MAC 端口](../../ports/netxduo/eth/README.md)和 [CH32V30x 芯片配置](../../soc/single/ch32v30x/README.md)。每个镜像仅编译对应板型的 `ethernet.c`，两块板均使用 8 MHz 外部晶振和 96 MHz 系统时钟。

| 构建预设 | 板型 | PHY 和时钟 |
| --- | --- | --- |
| `single-netx` | [CH32V307VCT6](../../boards/single/ch32v307/ethernet.c) | 片内 10M PHY，PLL3 为 60 MHz |
| `single-netx-v317` | [CH32V317WCU6](../../boards/single/ch32v317/ethernet.c) | RMII 百兆 PHY，PLL3 为 100 MHz，定义 `WCH_NETX_V317` |

先运行 `python tools/fetch.py --target <完整小写料号> --netx` 准备依赖，再按板型选择预设。

两个预设都定义 `NX_ENABLE_LOW_WATERMARK` 和 `NX_ENABLE_DUAL_PACKET_POOL`，用于[限制收包排队并分配控制包](../../ports/netxduo/eth/README.md#包和-dma)。CH32V317WCU6 另设 `NX_TCP_MAXIMUM_TX_QUEUE=4` 和 `NX_ENABLE_INTERFACE_CAPABILITY`，配合 4 个满长段的接收窗口。相关宏会影响 NetX 控制块布局。CMake 为协议栈、驱动和应用统一传递宏，更新后请重新配置并导出 MRS3 工程。

为保持 ETH DMA 在空闲时持续收包，此示例固定定义 `TX_NO_WFI`，空闲循环开启中断轮询，功耗会相应增加。MRS3 导出工程沿用相同配置。CMake 缓存中的通用选项 `TX_NO_WFI` 保持原值，仅对其他示例生效。

为 UDP 和 TCP 回显示例开启 [TraceX](../../docs/tracex.md) 时，对象表至少预留 13 项。除系统定时器线程、两个应用线程、两个包池、IP 实例和两个套接字外，协议栈还会建立 IP 线程、互斥锁、事件标志组、周期定时器和 TCP 快速定时器。缓冲区大小须结合 32 KiB SRAM 的实际链接余量单独设置。

NetX Duo `v6.5.2.202603b_rel` 没有专用 RV32 端口。这里核对上游 Cortex-M3/GNU 版 `nx_port.h` 的 SHA-256，在构建目录内生成青稞副本。该头文件仅使用小端 32 位 C 类型和 GCC 字节序内建函数，保留上游的调用上下文检查。构建时为协议栈和应用统一启用延后处理，并让 `NX_IP_PERIODIC_RATE` 跟随 `TX_TIMER_TICKS_PER_SECOND`。

## USBX 设备

两个预设均用于 CH32V317WCU6 纯 M 态。先运行 `python tools/fetch.py --target ch32v317wcu6 --usbx`。系统时钟使用 8 MHz 外部晶振倍频至 144 MHz，USBHS PHY 的独立时钟由[板级代码](../../boards/single/ch32v317/usbhs.c)配置。

| 构建预设 | `WCH_USBX_WINUSB` | 设备接口 |
| --- | --- | --- |
| `single-usbx-v317` | `OFF`（默认） | USBX CDC ACM 虚拟串口 |
| `single-usbx-v317-winusb` | `ON` | 自定义批量接口，使用 USBX 的 Microsoft 扩展请求注册接口，不编译 CDC ACM 源文件 |

[usbx.cmake](usbx.cmake) 为同一份 [USBX 示例](../../examples/single/usbx.c) 装配设备栈和 [USBHS 控制器驱动](../../ports/usbx/usbhs/ux_dcd_wch.c)。官方 `ports/generic/inc/ux_port.h` 直接使用 ThreadX 的类型和中断保护。所有编译单元统一定义 `WCH_USBX`、`UX_INCLUDE_USER_DEFINE_FILE`，共享 [ux_user.h](../../configs/single/ux_user.h)。仅在 `WCH_EXAMPLE=usbx` 时可启用 `WCH_USBX_WINUSB`，启用后同名宏传给所有编译单元。两个预设均不编译 USB 主机和模拟控制器。

启用 [TraceX](../../docs/tracex.md) 时，CDC ACM 和 WinUSB 分别至少预留 16 和 11 个对象表项。32 KiB SRAM 下可用 `-DWCH_TRACE=ON -DWCH_TRACE_BYTES=4096 -DWCH_TRACE_OBJECTS=32`，示例会缩小收发缓冲区，给追踪数据预留空间。
