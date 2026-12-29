<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief TraceX 中断事件追踪示例说明。 -->

# TraceX 中断事件追踪（`TraceX/Interrupt/IsrTrace`）

## 示例功能

演示在真实硬件 PFIC 软中断（IRQ 14）与高优先级线程交互场景下捕获完整的中断事件轨迹：

1. 触发真实硬件软中断，经 `WCH_THREADX_IRQ` 统一汇编入口进入 `wch_irq_dispatch()`（端口层自动按 `mcause=14` 记录硬中断进出）。
2. 在软中断回调内部显式演示官方 `tx_trace_isr_enter_insert()` / `tx_trace_isr_exit_insert()` 与 `tx_trace_user_event_insert()`，并调用 `tx_semaphore_put()` 唤醒高优先级处理线程 `isr_hdlr`。
3. 冻结缓冲区后检查 `TX_TRACE_ISR_ENTER` 和 `TX_TRACE_ISR_EXIT` 的第二个信息字段。硬件中断号 14 和回调标识 140 必须各有 4 次进入和 4 次退出，另有 4 条用户标记。日志同时给出最后一次中断唤醒延迟。

## 主要 API

- `tx_trace_isr_enter_insert()` / `tx_trace_isr_exit_insert()`
- `tx_trace_user_event_insert()`
- `example_platform_irq_register()` / `example_platform_irq_trigger()`
- `tx_semaphore_put()` / `tx_semaphore_get()`

## 依赖组件

- ThreadX（开启 `TX_ENABLE_EVENT_TRACE`）
- 平台软中断向量（`WCH_EXAMPLE_SWI`，CMake 自动装配）

## 必要配置宏

- `TX_ENABLE_EVENT_TRACE`（自动启用）
- `WCH_EXAMPLE_SWI`（自动启用）

## 硬件要求

建议 RAM `>= 8 KiB` 的 WCH 青稞单核或双核目标，使用片内 PFIC IRQ 14 软中断。RAM 不超过 16 KiB 时采用 2560 B 缓冲，其他目标采用 4096 B，给 4 次唤醒和可能同时发生的节拍中断留出空间。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/trx-isr --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=TraceX/Interrupt/IsrTrace
cmake --build build/examples/trx-isr

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=TraceX/Interrupt/IsrTrace
cmake --build --preset dual-release
```

## 预期运行结果

- 每 1.2 秒捕获 4 次真实硬件软中断与线程唤醒序列：
  `[00000005][I][TRX_ISR] round=1 swi=4 isr_enter=8 isr_exit=8 marks=4 last_wake=... us irq14=4 app140=4`
  （因青稞端口 `wch_irq_dispatch` 与回调内显式调用各记录一对，4 次触发对应至少 8 对 `ISR_ENTER`/`ISR_EXIT`。）
- 在 PC 端 TraceX 的 `Interrupt` 泳道可直观看到软中断触发、`SP`（信号量释放）、中断退出后立即切往 `isr_hdlr` 的完整过程。

## 注意事项

- 在本仓库青稞端口下，凡经过 `WCH_THREADX_IRQ` 的外设中断都会自动记录真实硬件中断号的 `ISR_ENTER`/`ISR_EXIT`；若应用移植到未内置自动插桩的平台，则按本例显式调用 `tx_trace_isr_enter_insert()` / `tx_trace_isr_exit_insert()` 即可。
