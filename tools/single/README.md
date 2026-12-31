<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 单核构建输入与工程导出。 -->

# 单核构建准备

[prepare.py](prepare.py) 由 [CMake](../../cmake/single/target.cmake) 自动调用。脚本按完整料号选择启动文件、存储范围和用户区尺寸，从 [devices.json](../../soc/common/devices.json) 读取时钟和中断路由。核对原厂 ZIP、源码及替换位置后，脚本在构建目录的 `device/` 中生成启动汇编、时钟代码（按需）、链接脚本、配置头和 `device.cmake`。原厂文件保持不变。

切换时基、ABI、堆或 PMP 用户区尺寸后，重新配置并构建。用[原厂工具](../README.md#用原厂工具烧录)写入 `single.bin`。移植验收时还要核对实际链接的向量、节拍入口和各区边界。

[单核 NetX Duo 示例](../../cmake/single/README.md)通过 `--netx` 选择 CH32V307EVT-3.22 的 8 MHz 外部晶振和 96 MHz 系统时钟配置，并校验 ETH 和 RCC 源码。CH32V307VCT6 使用 DBGMCU 读取芯片版本，CH32V317WCU6 使用 GPIO 配置 RMII。MRS3 导出时核对[ETH 端口](../../ports/netxduo/eth/README.md)与芯片层的头文件目录、板型宏、驱动及 PHY 源码，再复制本次生成的 `nx_port.h`，保留与 CMake 相同的节拍和协议栈配置。

[USBX 设备示例](../../cmake/single/README.md#usbx-设备)通过 `--usbx` 读取[目标清单](../../manifests/README.md)中的时钟设置。CH585M 用 CH585EVT-1.9 的 `CH58x_sys.c` 生成时钟代码，CH592F 用 CH592EVT-1.9 的 `CH59x_sys.c`。CH565W 和 CH569W 沿用原厂 `CH56x_clk.c`，在构建目录的链接脚本中把 USBHS 缓冲放到 RAMX。

CH32 系列还会校验 RCC 源码。CH32V317WCU6 用 144 MHz，可导出 USBHS 或 USBFS 单口工程。CH32X315MCU6 用 240 MHz，可导出 USBHS 的 CDC ACM 回显和等时示例工程。

[CH564C](../../boards/single/ch564/README.md) 的 USBHS 构建使用 20 MHz 外部晶振，生成 `clock.c` 时跳过原厂模板里的以太网 PHY 操作，USB PLL 直接使用 HSE。其他 CH564 封装仍走模板的 25 MHz 晶振配置。

导出时核对 USBX 版本、Generic 端口、配置头和控制器驱动，并检查 `wch-target.json` 的 `usbx_port`、`usbx_classes` 和可选的 `usbx_controller` 与缓存、编译宏和源文件一致。复合设备只支持 HS，MSC 使用构建目录生成的接收线程副本。

[导出 MRS3 工程](../README.md#导出-mounriver-studio-3mrs3工程)时，单核模板固定用 `-Os`，便于兼顾小容量芯片。CMake 的 Release 在 RAM 大于 8 KiB 时默认用 `-O3`。两者的二进制和栈用量可能不同，比较时要用各自的 ELF 和 BIN。
