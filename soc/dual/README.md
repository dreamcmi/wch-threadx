<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32H417 芯片级驱动：节拍、中断向量与双核 AMP 通信。 -->

# H4 双核芯片支持（`soc/dual/`）

这里按 `Core_V3F`、`Core_V5F` 和 `Run_Core` 选择芯片初始化、节拍、中断、内存保护和核间通信代码。

| 文件 | 作用 |
| --- | --- |
| [user_memory.c](user_memory.c) | 混合态下关闭 U 态改写中断状态的映射并锁定软件压栈设置，启用 PMP 后配置并读回本核的四个区域 |
| [platform.h](platform.h) | 声明板级和芯片接口：`wch_ticks`（本核硬件单调节拍计数，不受 `tx_time_set` 影响）、`wch_panic`、`wch_log`、`wch_tick_init`、`amp_init`、`amp_poll` |
| [timer_select.h](timer_select.h) | 读取 [wch_timers.h](../../configs/dual/wch_timers.h) 或 CMake 传入的编号，拼出外设指针（`TIMx`）、RCC 时钟宏、IRQ 号和向量名（`TIMx_IRQHandler`），编译期拦截非法编号（非 2～7）以及两核或测试定时器冲突 |
| [tick.c](tick.c) | 节拍驱动。`wch_tick_init()` 将 `HCLKClock`（默认 100 MHz）分频为 1 MHz 基准，按 `TX_TIMER_TICKS_PER_SECOND`（1000 Hz）产生更新中断并使能 `Software_IRQn`；`wch_tick_isr()` 清 `TIM_UIF`、递增 `wch_ticks`，默认调用上游 `_tx_timer_interrupt()`（开 `WCH_COMPACT_TICK` 时走内联的 `advance_tick()`） |
| [vectors.S](vectors.S) | 用 `WCH_THREADX_IRQ` 把选中的节拍定时器向量和软件中断 `SW_Handler` 分别绑到 `wch_tick_isr` 和 `wch_sw_isr` |
| [amp.c](amp.c) | 双核 AMP 握手演示（仅 `Run_Core == 2` 时编入）。V3F 在唤醒 V5F 前通过 `amp_init()` 初始化 IPC 通道 0/1 和 `0x2017F000` 处的 4 KiB 共享 RAM；运行后两端轮询 `amp_poll()`，用 `HSEM_ID1` 互斥保护共享计数并加 `fence iorw, iorw` 屏障，超过 5 秒无进展报 `0xA1`，数据或序号校验失败报 `0xA2` / `0xA3` |

## 常用改动提示

- 换节拍定时器直接改 [configs/dual/wch_timers.h](../../configs/dual/wch_timers.h) 或在 CMake 传 `-DWCH_V3F_TIM=.. -DWCH_V5F_TIM=..`，不要手改 `vectors.S` 里的向量名。
- `tick.c` 里不操作 `RCC`。所有定时器的时钟使能和 `NVIC_SetAllocateIRQ` 都在 V3F 唤醒 V5F 前由 `boot.c` 的 `route_timers()` 一次性完成，避免两核并发读改写 RCC。
- 接入自己的外设中断时，不要往 `vectors.S` 里塞业务代码，在应用目录另建 `.S` 文件用 `WCH_THREADX_IRQ` 绑定即可，写法见[移植说明](../../docs/porting.md#2-给自己的应用接入外设中断)。
