<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 单核通用板启动和故障记录。 -->

# 单核通用板

- [boot.c](boot.c) 包含固件版本串、`main`、`wch_panic()` / `wch_panic_detail()`、可选弱符号钩子 `wch_panic_hook()` 和 C 库堆边界检查。原厂复位代码完成后核对系统频率，再进入 ThreadX。发生故障时保留 `wch_fault`、`wch_fault_caller`（调用点 PC）、`wch_fault_detail`（附加状态值）及硬件异常 `mepc`/`mcause` 并关中断停机。[C 库堆](../../docs/threadx.md#3-改链接脚本把堆和-threadx-内存分开)默认预留 0 字节。
- [platform.h](platform.h) 引入统一故障码表 [wch_fault.h](../../ports/threadx/qingke/wch_fault.h)，并声明板级启动函数与供调试器查看的状态量。
- [ch585/](ch585/README.md) 为 CH585M-R1 的 P1 全速口或 P4 高速口检查时钟，配置引脚和中断优先级。
- [ch592/](ch592/README.md) 为 CH592F 的全速设备口检查时钟，配置 PB10、PB11 和 USB 中断优先级。
- [ch32x315/](ch32x315/README.md) 为 CH32X315MCU6 的 P1 高速 CDC ACM 回显配置 USBHS 时钟和中断。
- [ch32v307/](ch32v307/README.md) 提供 CH32V307VCT6 的 10BASE-T 内置 PHY 和 MAC，以及 CH32V307RCT6 开发板的 Flash 分区和 SPI NOR 总线配置。
- [ch32v317/](ch32v317/README.md) 为 NetX Duo 示例配置片内 RMII 和 10/100M PHY，为 USBX 示例配置 P4 高速口和 P6 全速口的共享时钟及各自的中断优先级。双口接线前先核对[供电隔离](ch32v317/README.md#双口供电)。

示例不初始化 LED 和串口。要加板子自己的外设，请先核对晶振和引脚，再从这里扩展。时钟来源、节拍选择和故障码见 [ThreadX 内核文档](../../docs/threadx.md)。
