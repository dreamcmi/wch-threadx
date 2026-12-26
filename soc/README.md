<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 芯片级支持代码目录说明。 -->

# 芯片支持目录（`soc/`）

这里放跟具体芯片型号相关的驱动和底层胶水代码，包括节拍定时器选择、中断向量绑定和双核硬件握手。同一颗芯片的不同开发板可以共用这里的代码。

- [dual/](dual/README.md) 放 H415、H416、H417 两个核用的节拍、中断向量和 AMP 核间通信。
- [single/](single/README.md) 维护单核型号的时钟和定时器表、节拍驱动与故障入口。
- [trace_clock.h](trace_clock.h) 供两组 `tick.c` 在启用 [TraceX](../docs/tracex.md) 时读取自动重装计数器，合并整拍数和拍内计数。V103 单独读取连续运行的 SysTick。

跟具体开发板绑定的晶振、串口引脚、上电引导顺序放在 [boards/](../boards/README.md)。
