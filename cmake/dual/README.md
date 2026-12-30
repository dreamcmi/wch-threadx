<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief H417 节拍、引导和链接脚本的构建分工。 -->

# H4 双核镜像怎么生成

H4 的 `abi` 目标定义 `WCH_SOC_CH32H4`。[组件配置头](../../configs/README.md)据此选择 H4 的默认值。片上外设驱动、双核通信和中断向量见 [soc/ch32h4/](../../soc/ch32h4/README.md)。

| 文件 | 作用 |
| --- | --- |
| [target.cmake](target.cmake) | 读取 [ch32h4_timers.h](../../configs/ch32h4_timers.h)（默认 SysTick0 / SysTick1）和 CMake 覆盖项（`systick` 或 `2`～`7`），拒绝两核共用同一 TIM，打印 SysTick 禁调 SDK 延时提示，并设置启动时的 `mstatus` 和 C 库堆上限 |
| [images.cmake](images.cmake) | 在构建目录生成链接脚本和启动汇编，接入板级启动、片上外设、AMP 以及各自的内核库 |
| [merge.cmake](merge.cmake) | 核对两个 BIN 的分区大小、料号、运行核、模式和示例用途，用 WCH objcopy 补齐核间空隙并合并 |
| [user-mode.cmake](user-mode.cmake) | 开启混合态时为用户代码、用户栈和向量表安排地址，并加入链接断言 |
| [netx.cmake](netx.cmake) | 调用[共用装配](../netx.cmake)建立 `netxduo` 静态库（设 `WCH_NETX_PAYLOAD=1568u`、双包池、低水位和硬件接收校验和），仅为运行 NetX Duo 的镜像挂载 ETH HAL、芯片层、板级 PHY 和共用驱动 |
| [usbx.cmake](usbx.cmake) | 为[共用 USBX 设备栈](../usbx.cmake)选择 P1 全速或 P2 高速的板级代码、中断入口、TIM6 和[控制器驱动](../../ports/usbx/README.md) |

`dual-usbx-fs`（CDC ACM）和 `dual-usbx-fs-winusb`（WinUSB）只生成 CH32H417QEU6 的 V3F 单核纯 M 态镜像 `v3f.elf` / `v3f.bin`，不生成 V5F、AMP 和组合镜像。两者均选择 `WCH_USBX_PORT=FS`，使用 [ux_user.h](../../configs/ux_user.h) 中的 H4 配置。USBFS 独占 TIM6，`WCH_V3F_TIM` 可保留默认 SysTick0 或改用其他空闲定时器。

两个预设默认允许在中断入口直接续传整包。设置 `-DWCH_USBFS_FAST_IRQ=OFF` 可强制使用 ThreadX 通用中断入口。Debug、无优化或启用 `WCH_TRACE` 时会自动回退，配置输出的 `fast IRQ` 和缓存的 `WCH_USBFS_FAST_IRQ_ACTIVE` 显示实际状态。H417 用信号量等待设备配置完成，启用 TraceX 时 CDC ACM 和 WinUSB 分别至少需要 17 和 12 项对象表。

[`dual-usbx-hs`、`dual-usbx-hs-stream`、`dual-usbx-hs-winusb`、`dual-usbx-multi-winusb`、`dual-usbx-winusb-serial`、`dual-usbx-composite` 和 `dual-usbx-multi-cdc`](../../examples/USBX/README.md) 选择 `WCH_USBX_PORT=HS`，构建 `v3f`、`v5f_boot`、`v5f` 和组合镜像 `v5f_pair.bin`。P2 独占 TIM6，两个核的节拍都要避开它。高速中断始终走 ThreadX 通用入口。V5F 运行时，`.usb_dma` 使用 V3F 引导堆和启动栈之间的 SRAM。链接脚本同时约束引导镜像的堆栈边界和应用镜像的 DMA 容量。P2 不提供 AMP 配置。

`dual-usbx-hs-stream` 仅用于 [P2 高速 CDC ACM 连续回显](../../examples/USBX/Device/CdcAcmEcho/README.md#连续回显)。该预设启用 `WCH_USBX_CDC_STREAM`，由发送线程在数据流末尾补 ZLP。普通回显用 `dual-usbx-hs`，保留 USBX 自动补 ZLP 的行为。

用 `dual-usbx-speed-cdc` 或 `dual-usbx-speed-winusb` 构建 [P2 定长吞吐测试](../../examples/USBX/Performance/ThroughputBench/README.md)。两者共用 EP1 OUT 和 EP2 IN，每次只启用一种设备类。测速上位机与普通回显固件的协议不同。

含 Addons、TLS、IPv6 或 FileX/LevelX 的[示例](../../examples/README.md)统一使用 `-Os`，仅生成 V5F 单核及 AMP 组合包（V3F 负责引导或运行 `ThreadX/Platform/DualCoreAMP` 伴随心跳）。独立 [NetX/Crypto/Standalone](../../examples/NetX/Crypto/Standalone/README.md) 保留三种运行模式，无需以太网；CH32H417QEU6 的 TLS 和独立 Crypto 均由 V3F 在启动时初始化硬件 RNG。

真实 NOR 是上述组合的例外。[H417 片内 Flash](../../boards/dual/README.md#片内-flash-存储分区) 仅接受 `ch32h417qeu6` 纯 M 态和显式选择的 `-DWCH_LEVELX_MEDIA=INTERNAL`，只生成 `single_v5f` 组合镜像。V3F 引导后保持休眠，V5F 独占控制器。启用该模式时，两个链接脚本都检查程序区不会覆盖最小容量下的第一个数据分区。

`v5f_boot` 只负责唤醒 V5F，登记时内核名和示例名均传空字符串。它和纯 M 态的运行核都使用 [fault.S](../../soc/ch32h4/fault.S) 处理 HardFault 与 NMI。其余运行镜像链接 ThreadX，通过 [examples.cmake](../examples.cmake) 挂载指定示例。

NetX Duo 的 IP 示例默认使用 `WCH_NETX_DRIVER=auto`。CMake 为 `ch32h417qeu6` 选择 ETH，为其他 H4 目标选择 RAM。选用 ETH 时，`v5f_boot` 与 `amp_v3f` 定义 `WCH_H4_ETH`，只负责 ETH 时钟和中断路由，不引入网络协议栈。

### V5F 的 NetX 以太网内存

[netx.cmake](netx.cmake) 根据所选 `NetX/*` 示例自动装配所需 Addons、IPv6、组播与 NetX Secure TLS（含 LTO 优化以适配 V5F 128 KiB 代码区），并支持 `-DWCH_NETX_DRIVER=RAM` 切换至官方虚拟驱动。

在 V5F 单核和 AMP 模式下，[netx.cmake](netx.cmake) 为以太网 DMA 单独划出系统 SRAM。回显示例使用 `[0x2014A000, 0x2017E000)`，共 208 KiB。服务示例的包池和收发槽较小，使用 `[0x20166000, 0x2017E000)`，共 96 KiB。两种配置都在 V3F 启动栈下方，避开 `0x2017F000` 起的共享区。

V3F 引导和 AMP 心跳镜像把 `__tx_free_memory_end` 限制在 DMA 区起点。链接脚本检查 C 库堆和启动栈边界，V5F 的 `.eth_dma` 段超出容量时链接失败。此段为 `NOLOAD`，包池创建和 MAC 初始化各自建立元数据。修改池大小或槽数后须同时重建两核镜像，检查各自的 map。V3F 独立运行时仍用本核原有布局。

默认构建生成五个独立 BIN 和[两个组合 BIN](../../docs/threadx.md#6-双核-h417-和排错速查)。单独构建 `single_v5f` 或 `amp` 时，只生成对应的组合镜像和所需输入。V5F 在文件中的偏移为 `0x10000`，前一段尾部至此处填 `0xFF`。修改时基后请完整构建，移植验收时在仓库外核对两核的 `wch_h4_timers` 和 ELF 加载段。
