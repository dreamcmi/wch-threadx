<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 严格优先级调度示例说明。 -->

# ThreadX 严格优先级调度（`ThreadX/Scheduler/PriorityScheduling`）

## 示例功能

最高优先级控制线程按“低（14）-> 中（10）-> 高（6）”的逆序同时唤醒 3 个工作线程，让它们同时处于就绪队列中，随后释放 CPU 并断言实际执行顺序恒为严格优先级序 `H -> M -> L`。

## 主要 API

- `tx_thread_create()`
- `tx_semaphore_create()` / `tx_semaphore_put()` / `tx_semaphore_get()`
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
cmake -G Ninja -B build/examples/tx-prio-sched --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Scheduler/PriorityScheduling
cmake --build build/examples/tx-prio-sched

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Scheduler/PriorityScheduling
cmake --build --preset dual-release
```

## 预期运行结果

- 每 400 ms 输出一轮验证结果，即使唤醒顺序是 `L->M->H`，实际执行顺序恒为 `HML`：
  `[00000040][I][TX_PRIO_SCHED] round=1 release=L->M->H actual=HML`
- `example_count` 每轮递增 1。

## 注意事项

- ThreadX 中优先级数值**越小**表示优先级**越高**（默认范围 `0` ~ `31`，`0` 为最高）。
- 若高优先级线程永不阻塞，低优先级线程将永远得不到调度机会（饥饿）。
