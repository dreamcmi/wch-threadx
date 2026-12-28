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

[Addons 和 Secure](../../examples/dual/README.md#netx-duo-应用服务) 预设使用 `-Os`，只生成 V5F 单核及 AMP 的四个子镜像和两个组合 BIN。V3F 的代码区为 64 KiB，承担引导或 AMP 心跳。独立 `netx_crypto` 使用 [Crypto 源码](../netx.cmake) 且保留三种运行模式，无需以太网。CH32H417QEU6 的 TLS 和独立 Crypto 均由 V3F 在启动时初始化 RNG。

`v5f_boot` 只负责唤醒 V5F，登记时内核名和示例名均传空字符串。它和纯 M 态的运行核都使用 [fault.S](../../soc/dual/fault.S) 处理 HardFault 与 NMI。其余四个镜像都链接 ThreadX，启用 M/U 时由 [context.S](../../ports/threadx/qingke/i/context.S) 接管异常。启用 `WCH_EXAMPLE=netx`（仅 `ch32h417qeu6` 纯 M 态）时，`v3f`、`v5f` 与 `amp_v5f` 链接 `netxduo` 并编译[双核回显示例](../../examples/dual/netx.c)；`v5f_boot` 与 `amp_v3f` 仅定义 `WCH_H4_ETH` 负责 ETH 时钟与中断路由，不引入网络协议栈。因 V3F 沿用 64 KiB 代码分区，`dual-netx` 预设继承 `dual-release`（仍带 `-g3` 调试符号）；无优化的 `Debug`（`-O0`）仅 `v5f` 与 `amp_v5f` 可放入 128 KiB 分区。

默认构建生成五个独立 BIN 和[两个组合 BIN](../../docs/threadx.md#6-双核-h417-和排错速查)。单独构建 `single_v5f` 或 `amp` 时，只生成对应的组合镜像和所需输入。V5F 在文件中的偏移为 `0x10000`，前一段尾部至此处填 `0xFF`。修改时基后请完整构建，移植验收时在仓库外核对两核的 `wch_h4_timers` 和 ELF 加载段。
