<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief H417 节拍、引导和链接脚本的构建分工。 -->

# H4 双核镜像怎么生成

| 文件 | 作用 |
| --- | --- |
| [target.cmake](target.cmake) | 读取 [wch_timers.h](../../configs/dual/wch_timers.h)（默认 SysTick0 / SysTick1）和 CMake 覆盖项（`systick` 或 `2`～`7`），拒绝两核共用同一 TIM，打印 SysTick 禁调 SDK 延时提示，并设置启动时的 `mstatus` 和 C 库堆上限 |
| [images.cmake](images.cmake) | 在构建目录生成链接脚本和启动汇编，接入板级启动、片上外设、AMP 以及各自的内核库 |
| [merge.cmake](merge.cmake) | 核对两个 BIN 的分区大小、料号、运行核、模式和示例用途，用 WCH objcopy 补齐核间空隙并合并 |
| [user-mode.cmake](user-mode.cmake) | 开启混合态时为用户代码、用户栈和向量表安排地址，并加入链接断言 |
| [netx.cmake](netx.cmake) | 调用[共用装配](../netx.cmake)建立 `netxduo` 静态库（设 `WCH_NETX_PAYLOAD=1568u`、双包池、低水位和硬件接收校验和），仅为运行 NetX Duo 的镜像挂载 ETH HAL、芯片层、板级 PHY 和共用驱动 |
| [usbx.cmake](usbx.cmake) | 为[共用 USBX 设备栈](../usbx.cmake)选择 P1 全速或 P2 高速的板级代码、中断入口、TIM6 和[控制器驱动](../../ports/usbx/README.md) |

`dual-usbx-fs`（CDC ACM）和 `dual-usbx-fs-winusb`（WinUSB）只生成 CH32H417QEU6 的 V3F 单核纯 M 态镜像 `v3f.elf` / `v3f.bin`，不生成 V5F、AMP 和组合镜像。两者均选择 `WCH_USBX_PORT=FS`，使用[双核系列配置](../../configs/dual/ux_user.h)。USBFS 独占 TIM6，`WCH_V3F_TIM` 可保留默认 SysTick0 或改用其他空闲定时器。

两个预设默认允许在中断入口直接续传整包。设置 `-DWCH_USBFS_FAST_IRQ=OFF` 可强制使用 ThreadX 通用中断入口。Debug、无优化或启用 `WCH_TRACE` 时会自动回退，配置输出的 `fast IRQ` 和缓存的 `WCH_USBFS_FAST_IRQ_ACTIVE` 显示实际状态。H417 用信号量等待设备配置完成，启用 TraceX 时 CDC ACM 和 WinUSB 分别至少需要 17 和 12 项对象表。

[`dual-usbx-hs` 和 `dual-usbx-hs-winusb`](../../examples/dual/README.md#usbx-高速设备) 选择 `WCH_USBX_PORT=HS`，构建 `v3f`、`v5f_boot`、`v5f` 和组合镜像 `v5f_pair.bin`。P2 独占 TIM6，两个核的节拍都要避开它。高速中断始终走 ThreadX 通用入口。V5F 运行时，`.usb_dma` 使用 V3F 引导堆和启动栈之间的 SRAM。链接脚本同时约束引导镜像的堆栈边界和应用镜像的 DMA 容量。P2 不提供 AMP 配置。

[Addons 和 Secure](../../examples/dual/README.md#netx-duo-应用服务) 预设使用 `-Os`，只生成 V5F 单核及 AMP 的四个子镜像和两个组合 BIN。V3F 的代码区为 64 KiB，承担引导或 AMP 心跳。独立 `netx_crypto` 使用 [Crypto 源码](../netx.cmake) 且保留三种运行模式，无需以太网。CH32H417QEU6 的 TLS 和独立 Crypto 均由 V3F 在启动时初始化 RNG。

`v5f_boot` 只负责唤醒 V5F，登记时内核名和示例名均传空字符串。它和纯 M 态的运行核都使用 [fault.S](../../soc/dual/fault.S) 处理 HardFault 与 NMI。其余四个镜像都链接 ThreadX，启用 M/U 时由 [context.S](../../ports/threadx/qingke/i/context.S) 接管异常。启用 `WCH_EXAMPLE=netx`（仅 `ch32h417qeu6` 纯 M 态）时，`v3f`、`v5f` 与 `amp_v5f` 链接 `netxduo` 并编译[双核回显示例](../../examples/dual/netx.c)；`v5f_boot` 与 `amp_v3f` 仅定义 `WCH_H4_ETH` 负责 ETH 时钟与中断路由，不引入网络协议栈。因 V3F 沿用 64 KiB 代码分区，`dual-netx` 预设继承 `dual-release`（仍带 `-g3` 调试符号）；无优化的 `Debug`（`-O0`）仅 `v5f` 与 `amp_v5f` 可放入 128 KiB 分区。

### V5F 的 NetX 以太网内存

[netx.cmake](netx.cmake) 由 `WCH_NETX_APP` 选择[客户端预设](../../examples/dual/README.md#双栈和加密客户端)。`client` 在同一接口启用 IPv4 和 IPv6，`tls13` 和 `dtls` 使用各自的 NetX Secure 配置。TLS 1.3 版本只给协议库开启跨文件优化，保留 V5F 的 128 KiB 代码区。网络库与应用必须共用同一组协议宏，不能跨预设复用目标文件。

[直连协议示例](../../examples/dual/README.md#直连协议示例)按功能选择 Addons 和 Secure。仅 `ssh` 调用 [netx-ssh.cmake](netx-ssh.cmake)，给服务线程分配 32 KiB 栈，预设为 C 库预留 96 KiB 堆。该镜像使用 NetX Duo TCP 和硬件 RNG，SSH 握手与 SFTP 由独立的 wolfSSH 库提供。

在 V5F 单核和 AMP 模式下，[netx.cmake](netx.cmake) 为以太网 DMA 单独划出系统 SRAM。回显示例使用 `[0x2014A000, 0x2017E000)`，共 208 KiB。服务示例的包池和收发槽较小，使用 `[0x20166000, 0x2017E000)`，共 96 KiB。两种配置都在 V3F 启动栈下方，避开 `0x2017F000` 起的共享区。

V3F 引导和 AMP 心跳镜像把 `__tx_free_memory_end` 限制在 DMA 区起点。链接脚本检查 C 库堆和启动栈边界，V5F 的 `.eth_dma` 段超出容量时链接失败。此段为 `NOLOAD`，包池创建和 MAC 初始化各自建立元数据。修改池大小或槽数后须同时重建两核镜像，检查各自的 map。V3F 独立运行时仍用本核原有布局。

默认构建生成五个独立 BIN 和[两个组合 BIN](../../docs/threadx.md#6-双核-h417-和排错速查)。单独构建 `single_v5f` 或 `amp` 时，只生成对应的组合镜像和所需输入。V5F 在文件中的偏移为 `0x10000`，前一段尾部至此处填 `0xFF`。修改时基后请完整构建，移植验收时在仓库外核对两核的 `wch_h4_timers` 和 ELF 加载段。
