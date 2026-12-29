<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 中断释放信号量示例说明。 -->

# ThreadX 中断释放信号量（`ThreadX/Interrupt/IsrSemaphore`）

## 示例功能

演示在真实硬件 PFIC 软中断中调用 `tx_semaphore_put()` 唤醒高优先级处理线程（`TX_EX_PRIO_HIGHEST`），并在中断退出抢占恢复后立即测量从 ISR 到线程执行的中断唤醒延迟（周期数与微秒数）。

## 主要 API

- `example_platform_irq_register()` / `example_platform_irq_trigger()`
- `tx_semaphore_put()`（ISR 上下文）
- `tx_semaphore_get()`（线程上下文）
- `example_platform_cycle_get()` / `example_cycles_to_us()`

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
cmake -G Ninja -B build/examples/tx-isr-sem --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Interrupt/IsrSemaphore
cmake --build build/examples/tx-isr-sem

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Interrupt/IsrSemaphore
cmake --build --preset dual-release
```

## 预期运行结果

- 每 250 ms 输出一次硬件软中断唤醒计数及中断到线程切换延迟：
  `[00000250][I][TX_ISR_SEM] handled=1 isr=1 wake_latency=... cycles (... us)`

## 注意事项

- 在 `tx_semaphore_put()` 释放信号量后，ThreadX 仅更新就绪队列和 `_tx_thread_execute_ptr`；真正切往高优先级线程发生在 `wch_irq_dispatch()` 退出最外层中断之时。
- 请勿在 ISR 中调用 `tx_semaphore_get(..., TX_WAIT_FOREVER)`，ISR 禁止阻塞。
