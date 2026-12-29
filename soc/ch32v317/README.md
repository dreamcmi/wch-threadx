<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32V317 高速 CDC ACM 的接收计时与中断绑定。 -->

# CH32V317 高速 CDC ACM 接收计时

[usbhs_gap.c](usbhs_gap.c) 核对 APB1 分频并打开 TIM2 时钟。[共用计时代码](../common/usb_gap_tim2.h)把 TIM2 配成 1 MHz 单次计时器。[vectors.S](../common/vectors.S) 将 TIM2 中断 44 绑定到 `wch_hs_gap_isr()`，经 ThreadX 统一入口调用 [USBHS 驱动](../../ports/usbx/usbhs/README.md#整包空闲检测)。USBHS 中断 85 的优先级更高。两个中断同时挂起时，先处理收发进度。

只有 [P4 高速 CDC ACM 回显](../../examples/USBX/Device/CdcAcmEcho/README.md#ch32v317wcu6-和-ch32h417qeu6)默认占用 TIM2。ThreadX 可用 SysTick 或 TIM3～TIM7。若要把 TIM2 留给其他用途，配置时加 `-DWCH_USBX_V317_GAP=OFF`，回显改用 2 个节拍的读超时。
