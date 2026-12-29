<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 单核时基、向量和芯片配置表。 -->

# 单核芯片层

- [devices.json](devices.json) 以 SDK 为键，保存原厂头文件、时钟、总线、定时器编号和对应 IRQ。部分封装只支持其中一部分，按 [routes()](../../tools/single/prepare.py) 进一步限制。
- [tick.c](tick.c) 负责时钟读回、PFIC、1 ms 节拍以及 SysTick（默认，兼容 V103 / CH569·CH573 / 其余青稞三种寄存器布局）和 TIM、TMR 的标志确认。`wch_tick_config` 随固件保留，便于校验。使用 SysTick 时内核启动后禁止调用原厂 SDK 的 SysTick 延时函数（`Delay_Init` / `Delay_Us` / `Delay_Ms`，CH569 含 `mDelayuS` / `mDelaymS`）。
- [vectors.S](vectors.S) 用强符号接管原厂节拍弱向量，普通中断走 `WCH_THREADX_IRQ`。CH32X315MCU6 将 P1 的 USBHS 中断 55 绑定到 [wch_usbhs_isr](../../ports/usbx/usbhs/usbhs_burst_dma.c)。CH32V317WCU6 按 [USBX 预设](../../cmake/single/README.md#usbx-设备)选择中断，P4 将 USBHS 中断 85 绑定到 [wch_usbhs_isr](../../ports/usbx/usbhs/usbhs_pingpong_dma.c)，P6 将 USBFS 中断 83 绑定到 [wch_usbfs_isr](../../ports/usbx/usbfs/usbfs_packet_dma.c)。仅 [USBHS 整包续传](../../ports/usbx/usbhs/README.md#整包续传)可在纯整数 M 态下直接返回，涉及内核服务的事务仍走统一入口。
- [usb_gap.h](usb_gap.h) 供 X315 和 V317 的 USBHS 驱动共用，负责 TIM2 单次计时、停表和清除到期标志。各芯片分别核对时钟和中断号。
- [usb_gap_tmr.c](usb_gap_tmr.c) 供 [CH585M](ch585/README.md) 和 [CH592F](../../boards/single/ch592/README.md) 共用。两者的 USBFS 中断号都是 22，TMR2 中断号都是 25。两者都在收到 64 B 整包且缓冲区未满时重启 TMR2，等待时间见 [USBFS 驱动说明](../../ports/usbx/usbfs/README.md)。CH585M 的 USBHS 也用这个计时器。
- [ch32x315/](ch32x315/README.md) 用 TIM2 中断 42 检测 USBHS EP1 OUT 整包后的空闲间隔。
- [ch32v317/](ch32v317/README.md) 在 P4 高速 CDC ACM 回显中用 TIM2 中断 44 检测 EP1 OUT 整包后的空闲间隔。
- [ch32v30x/](ch32v30x/README.md) 提供 V307RC 的内部 NOR 适配和 [NetX Duo ETH 端口](../../ports/netxduo/eth/README.md)的 V307、V317 MAC 配置。仅 `netx` 示例通过同一中断入口绑定 ETH IRQ77。
- [fault.S](fault.S) 提供纯 M 态下的 `NMI_Handler` / `HardFault_Handler`，只用寄存器记录 `mepc` 和 `mcause`，避免在坏栈上调用 C。
- [user_mode.c](user_mode.c)、[pmp.c](pmp.c) 与 [pmp_stub.c](pmp_stub.c) 仅在启用 `WCH_USER_MODE` 时由 CMake 按模块装配：负责核级 CSR 加固（`0xBC0` / `0x804`）与 4 区域静态 NAPOT PMP 配置，无硬件 PMP 或关闭 `WCH_PMP` 时链接空桩，不往纯 M 态文件中叠条件编译宏。

修改定时器或增加中断前先看 [ThreadX 内核文档](../../docs/threadx.md)。
