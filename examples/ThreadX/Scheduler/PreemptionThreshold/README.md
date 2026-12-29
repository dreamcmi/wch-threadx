<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 抢占阈值示例说明。 -->

# ThreadX 抢占阈值（`ThreadX/Scheduler/PreemptionThreshold`）

## 示例功能

演示 ThreadX 特色的抢占阈值（Preemption-Threshold）机制：低优先级工作线程（优先级 `14`）在临界阶段通过 `tx_thread_preemption_change()` 将自身抢占阈值临时提高到 `6`（`TX_EX_PRIO_HIGH`），随后同时唤醒中等优先级线程（优先级 `10`）与紧急线程（优先级 `4`）。结果验证：中等优先级线程被阈值拦截推迟，紧急线程依然能够即时穿透抢占；一旦工作线程恢复阈值为 `14`，中等优先级线程立即获得抢占执行。

## 主要 API

- `tx_thread_preemption_change()`
- `tx_thread_create()`（配置初始 `preempt_threshold`）
- `tx_semaphore_create()` / `tx_semaphore_get()` / `tx_semaphore_put()`
- `tx_thread_sleep()`

## 依赖组件

- ThreadX

## 必要配置宏

- 不得定义 `TX_DISABLE_PREEMPTION_THRESHOLD`（本仓默认启用抢占阈值）
- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）

## 硬件要求

无特殊外设要求，支持全部单核及双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-preempt-th --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Scheduler/PreemptionThreshold
cmake --build build/examples/tx-preempt-th

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Scheduler/PreemptionThreshold
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮输出验证结果，`urgent_pierced=1`（紧急线程成功穿透）、`med_blocked=1`（中优先级线程在临界阶段未抢占）、`med_after` 随轮次递增（恢复阈值后立即补执行）：
  `[00000090][I][TX_PREEMPT_TH] round=1 urgent_pierced=1 med_blocked=1 med_after=1`
- `example_count` 每轮递增 1。

## 注意事项

- 抢占阈值数值必须**小于等于**线程自身优先级（即保护门槛不低于自身优先级），否则 `tx_thread_preemption_change()` 返回 `TX_THRESH_ERROR`。
- 与直接关闭中断或锁全局调度器相比，抢占阈值可避免阻塞高于阈值的紧急任务和所有硬件中断，减少关键路径抖动。
- 调用 `tx_thread_priority_change()` 修改优先级时，内核会自动将抢占阈值重置为新的优先级值。
