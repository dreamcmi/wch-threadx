<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 中断设置事件标志示例说明。 -->

# ThreadX 中断设置事件标志（`ThreadX/Interrupt/IsrEventFlags`）

## 示例功能

演示单一中断向量聚合多个硬件状态源时，如何在真实 PFIC 软中断回调中调用 `tx_event_flags_set(..., TX_OR)` 合并置位不同事件标志（`RX_DONE`、`TX_EMPTY`、`DMA_HALF` 及组合位），并由高优先级线程通过 `tx_event_flags_get(..., TX_OR_CLEAR, ...)` 一次性消费。

## 主要 API

- `example_platform_irq_register()` / `example_platform_irq_trigger()`
- `tx_event_flags_set()`（ISR 上下文）
- `tx_event_flags_get()`（线程上下文，`TX_OR_CLEAR`）

## 依赖组件

- ThreadX
- 平台软中断向量（`WCH_EXAMPLE_SWI`）

## 必要配置宏

- `WCH_EXAMPLE_SWI`（由 `cmake/examples.cmake` 自动启用）

## 硬件要求

支持全部 WCH 青稞单核及双核目标，使用片内 PFIC IRQ 14 软中断。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-isr-flags --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Interrupt/IsrEventFlags
cmake --build build/examples/tx-isr-flags

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Interrupt/IsrEventFlags
cmake --build --preset dual-release
```

## 预期运行结果

- 每 200 ms 按 `0x01 -> 0x02 -> 0x04 -> 0x05` 轮流唤醒处理线程并统计各事件源累计次数：
  `[00000800][I][TX_ISR_EVT] events=0x05 rx=2 tx=1 dma=2 isr=4`

## 注意事项

- 事件标志位是按位合并（coalescing）的，不会记录同一位在被消费前重复置位的次数；若需要保留每次中断的独立数据负载，请使用队列（参见 `ThreadX/Interrupt/IsrQueue`）。
