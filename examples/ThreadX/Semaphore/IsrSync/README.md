<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 中断与线程信号量同步示例说明。 -->

# ThreadX 中断与线程信号量同步（`ThreadX/Semaphore/IsrSync`）

## 示例功能

演示经典的“中断顶半部（ISR）+ 线程底半部（Handler Thread）”同步模型：使用平台层封装的真实硬件 PFIC 软中断（IRQ 14，`WCH_THREADX_IRQ` 汇编入口），在中断服务程序 `swi_isr_callback()` 内仅调用 ISR 安全的 `tx_semaphore_put()` 唤醒高优先级处理线程，并利用平台高精度计数器测量从 ISR 到线程恢复执行的端到端唤醒延迟。

## 主要 API

- `example_platform_irq_register()` / `example_platform_irq_trigger()`
- `tx_semaphore_create()`
- `tx_semaphore_put()`（在真实硬件 ISR 中调用）
- `tx_semaphore_get()`
- `example_platform_cycle_get()` / `example_cycles_to_us()`

## 依赖组件

- ThreadX
- 平台软中断向量 `examples/platform/wch/example_swi_vector.S`（构建系统为本例自动启用 `WCH_EXAMPLE_SWI`）

## 必要配置宏

- `WCH_EXAMPLE_SWI`（由 `cmake/examples.cmake` 自动为 `ThreadX/Semaphore/IsrSync` 开启）
- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）

## 硬件要求

支持所有具备 PFIC IRQ 14 软件中断的 WCH 青稞单核及双核目标（无需外接引脚连线）。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-sem-isr --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Semaphore/IsrSync
cmake --build build/examples/tx-sem-isr

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Semaphore/IsrSync
cmake --build --preset dual-release
```

## 预期运行结果

- 每 300 ms 触发一次 PFIC IRQ 14 软中断，高优先级处理线程即时唤醒并输出中断总次数与微秒级唤醒延迟：
  `[00000300][I][TX_SEM_ISR] handled=1 isr_total=1 wake_latency=6us tick=300`
- `example_count` 随已处理中断次数递增。

## 注意事项

- 在中断服务程序内**严禁**调用阻塞服务、互斥量（`tx_mutex_get/put`）或耗时日志输出；耗时解析、协议处理和串口打印应统一下沉到处理线程中完成。
- 使用 WCH 青稞端口时，凡调用 ThreadX API 的外设中断必须通过 `WCH_THREADX_IRQ` 汇编入口接入，不可叠加 `__attribute__((interrupt))` 修饰 C 回调。
- 必须在调用 `example_platform_irq_register()` 使能中断**之前**完成 `tx_semaphore_create()` 初始化。
