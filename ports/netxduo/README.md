<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief NetX Duo 网络驱动按以太网控制器 IP 选择。 -->

# NetX Duo 网络端口

按 MAC 寄存器和 DMA 描述符格式选择端口。CH32V307、CH32V317 和 CH32H417 使用同一套 [ETH MAC](eth/README.md)，分别连接片内 10M 与 10/100M PHY，共用一份 `wch_netx_driver()`。整体适配情况、实测速率和移植方法见 [docs/netxduo.md](../../docs/netxduo.md)。

| 改动对象 | 入口 |
| --- | --- |
| NetX 驱动命令、收发队列和包所有权 | [eth/netx_driver.c](eth/netx_driver.c)、[eth/netx_driver.h](eth/netx_driver.h) |
| 原厂寄存器、芯片修订版、MAC 初始化和中断绑定 | [CH32V30x 芯片层](../../soc/single/ch32v30x/README.md)、[H4 双核芯片层](../../soc/dual/README.md) |
| 引脚、时钟、PHY 复位和链路协商 | [V307](../../boards/single/ch32v307/README.md)、[V317](../../boards/single/ch32v317/README.md)、[H417](../../boards/dual/README.md) |
| IP 地址、包池和回显服务 | [共用回显逻辑](../../examples/netx_echo.h)、[单核示例](../../examples/single/README.md#netx-duo-直连回显)、[双核示例](../../examples/dual/README.md#netx-duo-直连回显) |

[共用协议栈装配](../../cmake/netx.cmake)校验并生成青稞 `nx_port.h`；[单核构建入口](../../cmake/single/netx.cmake)与[双核构建入口](../../cmake/dual/netx.cmake)分别按目标选择网络端口、芯片实现和板级文件。

接入新芯片时，先核对 MAC 寄存器、描述符、DMA 所有权和中断清除方式。兼容的控制器可以复用现有端口。不同控制器使用独立目录，每个镜像只选择一套驱动。
