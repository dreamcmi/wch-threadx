<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 处理器端口和中间件控制器端口目录说明。 -->

# 移植端口目录（`ports/`）

- [ThreadX](threadx/README.md) 按处理器和 ABI 组织。青稞端口的公共调度在 [qingke/](threadx/qingke/README.md)，寄存器现场分别在 [i/](threadx/qingke/i/README.md) 和 [e/](threadx/qingke/e/README.md)。
- [FileX](../docs/filex.md) 使用官方 Generic 端口。RAM 盘使用官方驱动，读写 NOR 卷时调用 [LevelX 接口](levelx/README.md)。
- [存储器接口](storage/README.md) 定义同步 NOR 分区和 SPI NOR 器件识别接口，独立于板级引脚和文件系统。
- [NetX Duo](netxduo/README.md) 按网络控制器 IP 组织。[ETH](netxduo/eth/README.md) 处理 MAC、DMA 描述符和 NetX 包的交接。
- [USBX](usbx/README.md) 按 USB 控制器 IP 组织。[USBHS](usbx/usbhs/README.md) 和 [USBFS](usbx/usbfs/README.md) 分别管理高速口和全速口的设备端枚举、端点和 DMA。

[soc/](../soc/README.md) 按芯片系列存放定时器驱动、中断向量表和双核通信代码，通用实现见 [soc/common/](../soc/common/README.md)。开发板时钟、串口和启动顺序在 [boards/](../boards/README.md)。
