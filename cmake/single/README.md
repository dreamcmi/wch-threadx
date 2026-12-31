<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 单核构建入口和镜像选择。 -->

# 单核构建

[target.cmake](target.cmake) 与 [user-mode.cmake](user-mode.cmake) 检查 `WCH_TIM`、整数模式以及按内核硬件能力划分的 `WCH_USER_MODE` / `WCH_PMP` / `WCH_USER_CODE_SIZE` / `WCH_USER_DATA_SIZE`（默认均关闭），调用 [prepare.py](../../tools/single/prepare.py) 生成启动文件、核级能力头与链接脚本，登记增量构建需要跟踪的原厂文件。

[images.cmake](images.cmake) 使用 `single_evt` 编译启动汇编和时钟代码，通过 [examples.cmake](../examples.cmake) 按 `-DWCH_EXAMPLE=<组件/分类/示例>`（或 `auto` / 兼容短名）装配对应示例与中间件。默认 `auto` 在纯 M 态选 [ThreadX/Thread/SingleThread](../../examples/ThreadX/Thread/SingleThread/example.c)，开启 `WCH_USER_MODE` 时选 [ThreadX/Platform/UserMode](../../examples/ThreadX/Platform/UserMode/example.c)。

选芯片时使用 `-DWCH_TARGET=完整小写料号`，每个料号和配置各用一个目录。[images.cmake](images.cmake) 根据料号清单定义 `WCH_RAM_KB`，[tx_user.h](../../configs/tx_user.h) 据此选择栈大小和软件定时器的运行方式。调试版仍保留符号，8 KiB RAM 及以下同时启用 `-Os`。

## FileX RAM 盘

[filex.cmake](filex.cmake) 编译官方 FileX。库和应用共用 Generic 端口、单核 ABI 和 [fx_user.h](../../configs/fx_user.h)。`WCH_EXAMPLE=filex` 使用 RAM 盘，预设和内存要求见 [FileX RAM 盘](../../docs/filex.md)。

## V307RC 持久存储

`WCH_EXAMPLE=levelx` 指向 [NorFileSystem](../../examples/LevelX/FileX/NorFileSystem/README.md)，默认使用 RAM 模拟。使用真实 NOR 时必须显式指定 `WCH_LEVELX_MEDIA=INTERNAL` 或 `SPI`。[levelx.cmake](levelx.cmake) 分别链接片内驱动和 EVT 的 Flash 库，或板载 SPI NOR 驱动。两个硬件镜像的程序区均限于前 128 KiB。

[NorFlash](../../examples/FileX/Storage/NorFlash/README.md) 和 [DriverAdapter](../../examples/LevelX/NOR/DriverAdapter/README.md) 只支持真实 NOR。在新构建目录中省略介质、选择 `RAM` 或拼写错误都会在配置时被拒绝。不同介质请使用独立构建目录，以免复用上次选择。

两个预设都在 CH32V307RCT6 开发板上以纯 M 态运行。[启动文件生成脚本](../../tools/single/prepare.py) 按 `WCH_STORAGE_MHZ` 选择 HSI 时钟配置，默认 96 MHz，也可指定 8 MHz。

[LevelX 示例总览](../../examples/LevelX/README.md)给出了 RAM 模拟与 CH32V307RC 片内/SPI NOR 介质的构建命令。换板时，按[存储器接口](../../ports/storage/README.md)调整驱动和接线。

## NetX Duo 网络

不使用 IP 栈时可单独编译 [NetX/Crypto/Standalone](../../examples/NetX/Crypto/Standalone/README.md)。网络示例可按需通过 `-DWCH_NETX_DRIVER=ETH|RAM` 切换硬件以太网与官方 RAM 虚拟驱动（见 [examples/NetX/README.md](../../examples/NetX/README.md)）。

[netx.cmake](netx.cmake) 调用[共用协议栈装配](../netx.cmake)，为纯 M 态 [NetX Duo 示例](../../examples/NetX/README.md) 装配 IPv4/IPv6 协议栈、[ETH MAC 端口](../../ports/netxduo/eth/README.md)和 [CH32V30x 芯片配置](../../soc/ch32v30x/README.md)。每个镜像仅编译对应板型的 `ethernet.c`，两块板均使用 8 MHz 外部晶振和 96 MHz 系统时钟。

| 构建预设 | 板型 | PHY 和时钟 |
| --- | --- | --- |
| `single-netx` | [CH32V307VCT6](../../boards/single/ch32v307/ethernet.c) | 片内 10M PHY，PLL3 为 60 MHz |
| `single-netx-v317` | [CH32V317WCU6](../../boards/single/ch32v317/ethernet.c) | RMII 百兆 PHY，PLL3 为 100 MHz，定义 `WCH_NETX_V317` |

先运行 `python tools/fetch.py --target <完整小写料号> --netx` 准备依赖，再按板型选择预设。

两个预设都定义 `NX_ENABLE_LOW_WATERMARK` 和 `NX_ENABLE_DUAL_PACKET_POOL`，用于[限制收包排队并分配控制包](../../ports/netxduo/eth/README.md#包和-dma)。CH32V317WCU6 另设 `NX_TCP_MAXIMUM_TX_QUEUE=4` 和 `NX_ENABLE_INTERFACE_CAPABILITY`，配合 4 个满长段的接收窗口。相关宏会影响 NetX 控制块布局。CMake 为协议栈、驱动和应用统一传递宏，更新后请重新配置并构建。

为保持 ETH DMA 在空闲时持续收包，此示例固定定义 `TX_NO_WFI`，空闲循环开启中断轮询，功耗会相应增加。CMake 缓存中的通用选项 `TX_NO_WFI` 保持原值，仅对其他示例生效。

为 UDP 和 TCP 回显示例开启 [TraceX](../../docs/tracex.md) 时，对象表至少预留 13 项。除系统定时器线程、两个应用线程、两个包池、IP 实例和两个套接字外，协议栈还会建立 IP 线程、互斥锁、事件标志组、周期定时器和 TCP 快速定时器。缓冲区大小须结合 32 KiB SRAM 的实际链接余量单独设置。

NetX Duo `v6.5.2.202603b_rel` 没有专用 RV32 端口。这里核对上游 Cortex-M3/GNU 版 `nx_port.h` 的 SHA-256，在构建目录内生成青稞副本。该头文件仅使用小端 32 位 C 类型和 GCC 字节序内建函数，保留上游的调用上下文检查。构建时为协议栈和应用统一启用延后处理，并让 `NX_IP_PERIODIC_RATE` 跟随 `TX_TIMER_TICKS_PER_SECOND`。

## USBX 设备

单核 USBX 预设只支持纯 M 态。先运行 `python tools/fetch.py --target <料号> --usbx`。下表列出带预设的评估板。构建 [IsoLoopback](../../examples/USBX/Device/IsoLoopback/README.md)、Audio 和 Video 时，还可以从 [usbx_iso](../../manifests/targets.json) 选择同一控制器的其他料号，按[接线表](../../ports/usbx/README.md#等时传输)配置 `WCH_TARGET` 和 `WCH_USBX_PORT`。

[CH585M 的 P1 和 P4](../../boards/single/ch585/README.md) 分别使用 USBFS 和 USBHS。[CH592F](../../boards/single/ch592/usbfs.c) 只用 USBFS，系统时钟为 60 MHz。两种芯片都支持 [CDC ACM 回显](../../examples/USBX/Device/CdcAcmEcho/README.md)和等时示例，启用 `TX_NO_WFI`，中断走 ThreadX 统一入口。[整包空闲检测](../../soc/ch5xx/usb_gap_tmr2.c)独占 TMR2，ThreadX 可选 SysTick、TMR0、TMR1 或 TMR3。

CH32X315MCU6 的 P1 高速口支持 [CDC ACM 回显](../../examples/USBX/Device/CdcAcmEcho/README.md#ch32x315mcu6)和等时示例。[板级配置](../../boards/single/ch32x315/README.md)使用 20 MHz 外部晶振，内核和 HCLK 均为 240 MHz。该镜像启用 `TX_NO_WFI`，中断走 ThreadX 统一入口，不能开启 `WCH_USBHS_FAST_IRQ`。[USBHS 接收计时](../../soc/ch32x315/README.md)独占 TIM2，ThreadX 可选 SysTick、TIM3 或 TIM4。

CH32V317WCU6 使用 8 MHz 外部晶振倍频至 144 MHz。[板级代码](../../boards/single/ch32v317/usb_phy.h)配置 USBHS PHY 的独立 PLL，USBFS 从中取得 48 MHz。

`WCH_USBX_V317_GAP` 默认为 `auto`，仅 `single-usbx-v317` 对应的 P4 高速 CDC ACM 回显用 [TIM2 检测空闲](../../soc/ch32v317/README.md)。此时 `WCH_TIM` 可选 SysTick 或 TIM3～TIM7。配置时加 `-DWCH_USBX_V317_GAP=OFF` 可释放 TIM2，恢复 2 个节拍的读超时。`WCH_USBHS_FAST_IRQ` 可独立开关。

| 构建预设 | `WCH_USBX_PORT` | 设备口 | `WCH_EXAMPLE` |
| --- | --- | --- | --- |
| `single-usbx-ch585m` | `HS` | P4 高速 | `USBX/Device/CdcAcmEcho` |
| `single-usbx-ch585m-stream` | `HS` | P4 高速，主机持续读写 | `USBX/Device/CdcAcmEcho`，启用 `WCH_USBX_CDC_STREAM` |
| `single-usbx-ch585m-fs` | `FS` | P1 全速 | `USBX/Device/CdcAcmEcho` |
| `single-usbx-ch592f-fs` | `FS` | 全速（PB10/PB11） | `USBX/Device/CdcAcmEcho` |
| `single-usbx-x315` | `HS` | P1 高速 | `USBX/Device/CdcAcmEcho` |
| `single-usbx-x315-stream` | `HS` | P1 高速，主机持续读写 | `USBX/Device/CdcAcmEcho`，启用 `WCH_USBX_CDC_STREAM` |
| `single-usbx-v317` | `HS` | P4 高速 | `USBX/Device/CdcAcmEcho` |
| `single-usbx-v317-winusb` | `HS` | P4 高速 | `USBX/Device/WinUsbBulk` |
| `single-usbx-v317-fs` | `FS` | P6 全速 | `USBX/Device/CdcAcmEcho` |
| `single-usbx-v317-fs-winusb` | `FS` | P6 全速 | `USBX/Device/WinUsbBulk` |

每个镜像只启用一个设备口。旧版双口预设已移除，[目标检查](../target.cmake)会拒绝 `WCH_USBX_PORT=BOTH`。迁移旧工程时请为所选端口新建构建目录。只有使用兼容短名 `WCH_EXAMPLE=usbx` 时，`WCH_USBX_WINUSB=ON` 才会把示例切换为 WinUSB。

[共用构建脚本](../usbx.cmake)按[控制器 IP](../../ports/usbx/README.md)选择驱动，再按示例编入所需的 USBX 设备类。[单核构建脚本](usbx.cmake)加入对应的板级时钟、计时器和中断配置。

启用 [TraceX](../../docs/tracex.md) 时，按镜像的 RAM 余量调整追踪缓冲和对象表。V317 只有 32 KiB SRAM，当前高速回显示例的收发块大小固定，不会在启用追踪时自动缩小。
