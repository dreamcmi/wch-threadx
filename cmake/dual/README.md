<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief H417 节拍、引导和链接脚本的构建分工。 -->

# H4 双核镜像怎么生成

| 文件 | 作用 |
| --- | --- |
| [target.cmake](target.cmake) | 读取 [wch_timers.h](../../configs/dual/wch_timers.h)（默认 SysTick0 / SysTick1）和 CMake 覆盖项（`systick` 或 `2`～`7`），拒绝两核共用同一 TIM，打印 SysTick 禁调 SDK 延时提示，并设置启动时的 `mstatus` 和 C 库堆上限 |
| [images.cmake](images.cmake) | 在构建目录生成链接脚本和启动汇编，接入板级启动、片上外设、AMP 以及各自的内核库 |
| [user-mode.cmake](user-mode.cmake) | 开启混合态时为用户代码、用户栈和向量表安排地址，并加入链接断言 |

`v5f_boot` 只负责唤醒 V5F，登记时内核名和示例名均传空字符串。它和纯 M 态的运行核都使用 [fault.S](../../soc/dual/fault.S) 处理 HardFault 与 NMI。其余四个镜像都链接 ThreadX，启用 M/U 时由 [context.S](../../ports/threadx/qingke/i/context.S) 接管异常。组合 BIN 由 [check.py](../../tools/check.py) 校验后再生成，V5F 起点和两核 RAM 范围见 [layout.py](../../tools/dual/layout.py)。
