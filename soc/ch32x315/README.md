<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32X315 的 USBHS 整包空闲计时与中断。 -->

# CH32X315 USBHS 空闲计时

[usbhs_gap.c](usbhs_gap.c) 核对 HCLK 频率并打开 TIM2 时钟。[共用计时代码](../common/usb_gap_tim2.h)中的 `wch_hs_gap_init()` 将 240 MHz 的 HCLK 分频到 1 MHz，设置单脉冲模式，首包到达前停表。[中断入口](../common/vectors.S)通过 `WCH_THREADX_IRQ` 将 TIM2 中断 42 交给 `wch_hs_gap_isr()`。

当 USBHS 和 TIM2 中断同时挂起时，优先处理 USBHS。计时器重装或停表时清除更新标志，避免旧中断提前交付下一次读请求。[USBHS 驱动](../../ports/usbx/usbhs/README.md#x315-p1-突发传输)在计时到期后检查 DMA 进度，决定继续等待还是交付已收数据。

这个示例独占 TIM2。ThreadX 默认使用 SysTick，也可选 TIM3 或 TIM4。使用 SysTick 时，内核启动后禁止调用原厂的 `Delay_Init`、`Delay_Us` 和 `Delay_Ms`。
