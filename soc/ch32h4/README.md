<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32H415、CH32H416 和 CH32H417 的节拍、中断向量、以太网、USB 设备和双核 AMP 通信。 -->

# H4 双核芯片支持（`soc/ch32h4/`）

H415、H416 和 H417 按 `Core_V3F`、`Core_V5F` 和 `Run_Core` 选择芯片初始化、节拍、中断、内存保护和核间通信代码。

| 文件 | 作用 |
| --- | --- |
| [user_memory.c](user_memory.c) | 混合态下关闭 U 态改写中断状态的映射并锁定软件压栈设置，启用 PMP 后配置并读回本核的四个区域 |
| [platform.h](platform.h) | 声明板级和芯片接口，包括 `wch_ticks`（本核硬件单调节拍计数，不受 `tx_time_set` 影响）、`wch_panic`、`wch_log`、`wch_tick_init`、`amp_init`、`amp_poll` |
| [timer_select.h](timer_select.h) | 读取 [ch32h4_timers.h](../../configs/ch32h4_timers.h) 或 CMake 传入的时基配置（默认 `WCH_TIM_SYSTICK=255`，可选 `2`～`7`），拼出 SysTick0/SysTick1 或 `TIMx` 宏、IRQ 号和向量名，编译期拦截非法配置和两核 TIM 冲突 |
| [tick.c](tick.c) | 节拍驱动。默认配置 `SysTick0`（V3F）/`SysTick1`（V5F）按 `HCLKClock` 产生 1 kHz 节拍，并对共享 `SysTick0->ISR`（RW0）执行单次原子写清标志。切到硬件 TIM 时分频为 1 MHz 基准。`wch_tick_isr()` 递增 `wch_ticks` 后调用 `_tx_timer_interrupt()`（开 `WCH_COMPACT_TICK` 时走 `advance_tick()`） |
| [vectors.S](vectors.S) | 用 `WCH_THREADX_IRQ` 把选中的节拍向量绑定到 `wch_tick_isr`。开启 `WCH_NETX` 时同时将 `ETH_IRQHandler` 绑定到 `wch_eth_isr` |
| [usb_gap_tim6.h](usb_gap_tim6.h) | USBFS 与 USBHS 共用的 TIM6 计时操作。按 HCLK 分频到 1 MHz，配置单次计时，停表时清除到期标志，在中断中检查 UIF 以过滤旧的挂起请求 |
| [usbfs_gap.c](usbfs_gap.c) | V3F 单核 USBFS 的 EP1 OUT 收到满包且还能继续接收时重新计时 155 µs，保持固定重装值 |
| [usbfs_irq.S](usbfs_irq.S) | 将 USBFS（IRQ 67）与 TIM6（IRQ 100）接入 [USBFS 设备驱动](../../ports/usbx/usbfs/README.md)。启用 `WCH_USBFS_FAST_IRQ` 时，可直接续传的整包走快速入口，其余事务和 TIM6 到期处理走 ThreadX 统一入口 |
| [usbhs_gap.c](usbhs_gap.c) | USBHS 的 `wch_hs_gap_start(us)` 按驱动指定的空闲时长重新计时，同时清零计数器和预分频器。确认到期后调用 `wch_hs_gap_elapsed()` |
| [usbhs_irq.S](usbhs_irq.S) | USBHS（IRQ 56）和 TIM6（IRQ 100）经运行核的 ThreadX 统一入口分别调用 `wch_usbhs_isr()` 和 `wch_hs_gap_isr()` |
| [ethernet.h](ethernet.h)、[ethernet.c](ethernet.c) | 为共用 [ETH MAC 端口](../../ports/netxduo/eth/README.md) 配置收发槽（回显 16 / 64，服务 8 / 16）、32 字节接收尾余量、[接收游标恢复](../../ports/netxduo/eth/README.md#h417-接收游标恢复)、IPv4 直递与硬件接收校验和，实现出厂 MAC 读取、MDIO 读和 100 MHz HCLK 下的 MAC 初始化 |
| [netx_random.h](netx_random.h)、[netx_random.c](netx_random.c) | CH32H417QEU6 的 NetX Secure 和独立 NetX Crypto 硬件随机数源。V3F 使能 RNG 并等待就绪，运行应用的核取数。超时或时钟、种子异常时以 `0x14` 停机，检查 `wch_fault_detail` 的 RNG 状态 |
| [fault.S](fault.S) | 纯 M 态和 V3F 引导镜像的 HardFault、NMI 入口。保存异常 CSR，重建 `gp` 和本核启动栈，再进入[板级停机处理](../../boards/dual/README.md#故障现场wch_fault) |
| [amp.c](amp.c) | 双核 AMP 握手演示（仅 `Run_Core == 2` 时编入）。V3F 在唤醒 V5F 前通过 `amp_init()` 初始化 IPC 通道 0/1 和 `0x2017F000` 处的 4 KiB 共享 RAM。运行后两端轮询 `amp_poll()`，用 `HSEM_ID1` 互斥保护共享计数并加 `fence iorw, iorw` 屏障，超过 5 秒无进展报 `0xA1`，数据或序号校验失败报 `0xA2` / `0xA3` |

## 片内 Flash 适配

[internal_nor.c](internal_nor.c) 和 [internal_nor.h](internal_nor.h) 为[板级保留分区](../../boards/dual/README.md#片内-flash-存储分区)提供同步 NOR 回调。仅用于 CH32H417QEU6 的 V5F 单核纯 M 态。按 CH32H417EVT-1.81 的 `FLASH_GetCapacity()` 读取 `FLASH_CFGR0` 位 28，单 Flash 为 480 KiB、4 KiB 页，双 Flash 为 960 KiB、8 KiB 页。每页前 4 KiB 对应一个逻辑块，其余空间不分配给其他用途。挂载核对芯片 ID、写保护、容量、起点、保留空间和块头，不改选项字。

每个分区含八个物理页，首个页保留卷标识，另七页交给 [LevelX 适配层](../../ports/levelx/README.md)。物理擦除值为 `0xE339E339`，数据字与 `0x1CC61CC6` 异或，映射为逻辑全 1。块头的 11 个字采用顺序追加的 8 字节记录，依次写编号、数据、编号反码。遇到记录缺口、未完整提交或非法置位时停止挂载。改变 LevelX 块头布局时需同步检查此编码。

V5F 从 ITCM 执行，进入驱动时退出增强读模式。调用 EVT 的 `FLASH_ProgramHalfWord()` 或 `FLASH_ErasePage()` 时保存中断状态、解锁控制器，操作完成后重新上锁并同步总线。编程逐半字读回，擦除后验证整个物理页。编程或擦除会延迟中断，不适用于有严格中断时延限制的场景。

## 常用改动提示

- 换节拍源直接改 [configs/ch32h4_timers.h](../../configs/ch32h4_timers.h) 或在 CMake 传 `-DWCH_V3F_TIM=.. -DWCH_V5F_TIM=..`（`systick` 或 `2`～`7`），不用改 `vectors.S` 里的向量名。使用 SysTick 时禁止在内核启动后调用原厂 SDK 的 `Delay_Init` / `Delay_Us` / `Delay_Ms`。
- `tick.c` 里不操作 `RCC`。两核的节拍定时器由 `boot.c` 的 `route_timers()` 在 V3F 唤醒 V5F 前统一开启时钟并分配中断，避免两核并发读改写 RCC。
- [H417 USBFS](../../boards/dual/README.md#p1-全速-usb-设备口) 在应用线程中单独开启 TIM6 时钟并分配中断。`WCH_V3F_TIM` 不能选 `6`，建议保留默认的 SysTick0。USBFS 中断优先级为 `0x90`，先于 TIM6 的 `0xA0` 处理已完成的包。
- [H417 USBHS](../../boards/dual/README.md#p2-高速-usb-设备口) 由 V3F 在启动时统一分配中断，USBHS 与 TIM6 优先级均为 `0x80`。运行 USBX 的核独占 TIM6，相应的 `WCH_V3F_TIM` 或 `WCH_V5F_TIM` 不能选 `6`。P1 和 P2 分开构建，均不支持 AMP。
- 接入自己的外设中断时，不要往 `vectors.S` 里塞业务代码，在应用目录另建 `.S` 文件用 `WCH_THREADX_IRQ` 绑定即可，写法见 [ThreadX 外设中断接入](../../docs/threadx.md#5-接节拍和自己的外设中断)。
