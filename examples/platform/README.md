<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 示例平台适配层说明：WCH 青稞 RISC-V 实现与 ARM Cortex-M / STM32CubeMX 移植指引。 -->

# 平台适配层（`examples/platform/`）

本目录将所有硬件相关代码与应用示例隔离。所有示例只依赖 `examples/common/include/` 提供的硬件无关接口与统一的 `UINT example_init(void)` 入口，不直接包含芯片头文件（WCH 专属特权态/双核示例除外）。

## 已提供的 WCH 青稞 RISC-V 实现（`wch/`）

| 文件 | 用途 |
| --- | --- |
| [example_app_entry.c](wch/example_app_entry.c) | 唯一的 `tx_application_define()` 入口，保存 `first_unused_memory`、注册线程栈错误回调并调用当前示例的 `example_init()` |
| [example_platform_wch.c](wch/example_platform_wch.c) | 实现控制台输出（CH32H417 经 USART2 输出，单核同步写入静态环形缓冲 `example_log_ring`）、高精度周期读取、PFIC 软中断（IRQ 14）与故障停机 |
| [example_swi_vector.S](wch/example_swi_vector.S) | 当示例启用中断交互时，通过 `WCH_THREADX_IRQ` 将 `SW_Handler` 绑定到 `example_platform_swi_isr` |

高精度采样读取本核节拍数、到期标志和拍内计数。采样中遇到计数器重装或中断交付时会重读，尚未交付的挂起节拍计入结果。此方法要求未积压多拍，读取过程不会清除硬件标志。CH32V103 的 SysTick 按 HCLK/8 连续计数，直接读取低 32 位。

硬件外设驱动直接复用仓库既有分层，不重复实现：

- **以太网 MAC/PHY**：[ports/netxduo/eth/](../../ports/netxduo/eth/README.md) 与 `boards/<single|dual>/`
- **USB Device 控制器（USBFS/USBHS）**：[ports/usbx/](../../ports/usbx/README.md) 与 `boards/<single|dual>/`
- **片内与 SPI NOR Flash**：[ports/levelx/](../../ports/levelx/README.md)、[ports/storage/](../../ports/storage/README.md) 与 `boards/single/ch32v307/`

## 移植到 ARM Cortex-M / STM32CubeMX 工程

将任一示例迁移到 STM32CubeMX / STM32CubeIDE（含 AZRTOS/ThreadX 包）时，只需完成以下四步：

1. **加入公共源码**：将 `examples/common/include/` 加入包含路径，编译 `examples/common/src/*.c`、组件对应 `common/` 与具体示例的 `example.c`。
2. **接入 `tx_application_define()`**：在 CubeMX 生成的 `App_ThreadX_Init()` 或 `tx_application_define()` 中调用 `example_init()`。
3. **实现 5 个平台钩子**（参考 `examples/common/include/example_platform.h`）：
   - `example_platform_putc(char ch)`：转发至 `HAL_UART_Transmit()` 或 SWO/ITM `ITM_SendChar()`。
   - `example_platform_cycle_get()` / `example_platform_cycle_freq_hz()`：开启 `CoreDebug->DEMCR` 与 `DWT->CTRL`，返回 `DWT->CYCCNT` 与 `SystemCoreClock`。
   - `example_platform_irq_register()` / `example_platform_irq_trigger()` / `example_platform_irq_disable()`：选一个空闲外设 IRQ，通过 `NVIC->STIR`（或 `EXTI->SWIER`）触发真实中断，在对应 `*_IRQHandler` 中调用 `_tx_thread_context_save()` / 回调 / `_tx_thread_context_restore()`。
   - `example_platform_abort(UINT code)`：调用 `Error_Handler()` 或停机断点。
4. **对接中间件底层驱动**：
   - NetX Duo：将 `nx_example_driver_entry` 替换为 STM32 ETH 驱动（如 `nx_stm32_eth_driver`）或在无网口时继续使用官方 `_nx_ram_network_driver`。
   - FileX / LevelX：RAM 盘与 NOR/NAND 模拟器开箱即用；挂载 SDMMC 或 QSPI/OSPI NOR 时替换为对应 HAL 块驱动。
   - USBX：将 `ux_example_dcd_start()` 替换为 `ux_dcd_stm32_initialize()` + `HAL_PCD_Start()`。
