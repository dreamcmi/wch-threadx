<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 内核与处理器相关的移植文件目录说明。 -->

# 内核端口目录（`ports/`）

这里放处理器相关的寄存器保存、线程切换、临界区和中断入口。

[ThreadX](threadx/README.md) 的青稞端口在 [qingke/](threadx/qingke/README.md)。改公共调度看这一层，改寄存器现场进 [i/](threadx/qingke/i/README.md) 或 [e/](threadx/qingke/e/README.md)。

芯片的定时器驱动、中断向量表和双核通信在 [soc/](../soc/README.md)。开发板时钟、串口和启动顺序在 [boards/](../boards/README.md)。
