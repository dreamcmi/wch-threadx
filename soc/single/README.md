<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 单核时基、向量和芯片识别表。 -->

# 单核芯片层

- [devices.json](devices.json) 以 SDK 为键，保存原厂头文件、时钟、总线、定时器编号和对应 IRQ。部分封装只支持其中一部分，按 [device.py](../../tools/single/device.py) 进一步限制。
- [chip_ids.json](chip_ids.json) 保存已核实的封装 ID、同一型号其他批次的 ID 和系列 ID。依据是原厂 `DBGMCU_GetCHIPID`、`GPIO_IPD_Unused` 和各系列 SFR 定义。没有可靠值时不允许自动连接下载。
- [tick.c](tick.c) 负责时钟读回、PFIC、1 ms 节拍以及 SysTick（默认，兼容 V103 / CH569·CH573 / 其余青稞三种寄存器布局）和 TIM、TMR 的标志确认。`wch_tick_config` 随固件保留，便于校验。使用 SysTick 时内核启动后禁止调用原厂 SDK 的 SysTick 延时函数（`Delay_Init` / `Delay_Us` / `Delay_Ms`，CH569 含 `mDelayuS` / `mDelaymS`）。
- [vectors.S](vectors.S) 用强符号接管原厂节拍弱向量，普通中断走 `WCH_THREADX_IRQ`。
- [fault.S](fault.S) 提供纯 M 态下的 `NMI_Handler` / `HardFault_Handler`，只用寄存器记录 `mepc` 和 `mcause`，避免在坏栈上调用 C。
- [user_mode.c](user_mode.c)、[pmp.c](pmp.c) 与 [pmp_stub.c](pmp_stub.c) 仅在启用 `WCH_USER_MODE` 时由 CMake 按模块装配：负责核级 CSR 加固（`0xBC0` / `0x804`）与 4 区域静态 NAPOT PMP 配置，无硬件 PMP 或关闭 `WCH_PMP` 时链接空桩，不往纯 M 态文件中叠条件编译宏。

修改定时器或增加中断前先看[单核移植说明](../../docs/single.md)。
