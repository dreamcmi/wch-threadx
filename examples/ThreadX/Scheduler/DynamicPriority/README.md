<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 动态优先级调整示例说明。 -->

# ThreadX 动态修改线程优先级（`ThreadX/Scheduler/DynamicPriority`）

## 示例功能

演示在运行期调用 `tx_thread_priority_change()` 动态提升与恢复线程优先级：默认状态下 `worker_a`（优先级 `14`）低于 `worker_b`（优先级 `10`），同时唤醒时总是 `B` 率先执行；动态将 `worker_a` 提权至 `6` 后，再次同时唤醒则 `A` 率先执行；随后再恢复 `worker_a` 回 `14`。

## 主要 API

- `tx_thread_priority_change()`
- `tx_thread_info_get()`
- `tx_semaphore_create()` / `tx_semaphore_get()` / `tx_semaphore_put()`
- `tx_thread_sleep()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）
- `TX_ENABLE_STACK_CHECKING`（可选，本仓默认开启）

## 硬件要求

无特殊外设要求，支持全部单核及双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-dyn-prio --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Scheduler/DynamicPriority
cmake --build build/examples/tx-dyn-prio

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Scheduler/DynamicPriority
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮验证提权前后调度赢家由 `B` 翻转为 `A` 并成功恢复原优先级 `14`：
  `[00000060][I][TX_DYN_PRIO] round=1 A(14) vs B(10)->B | A(6) vs B(10)->A | restored=14`
- `example_count` 每轮递增 1。

## 注意事项

- 调用 `tx_thread_priority_change()` 时，ThreadX 会**自动将目标线程的抢占阈值同步重置为新优先级**；若需要保留非默认抢占阈值，须随后重新调用 `tx_thread_preemption_change()`。
- 若被调整线程当前正在执行且调低了优先级，若有更高优先级线程处于就绪态，将在本 API 返回前立即发生抢占。
