<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 经典优先级反转现象示例说明。 -->

# ThreadX 优先级反转现象演示（`ThreadX/Scheduler/PriorityInversion`）

## 示例功能

复现经典的三线程（高 `6` / 中 `10` / 低 `14`）优先级反转问题：共享互斥锁刻意使用 `TX_NO_INHERIT` 创建。低优先级线程持有互斥锁期间，高优先级线程竞争该锁而阻塞；此时与该锁完全无关的中优先级线程就绪并抢占低优先级线程执行 80 ms，迫使高优先级线程多等待约 80 ms，总阻塞时长达到 ~100 ms。可与 [PriorityInheritance](../PriorityInheritance/README.md) 对比延迟差异。

## 主要 API

- `tx_mutex_create()`（使用 `TX_NO_INHERIT`）
- `tx_mutex_get()` / `tx_mutex_put()`
- `tx_semaphore_create()` / `tx_semaphore_get()` / `tx_semaphore_put()`
- `tx_time_get()`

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
cmake -G Ninja -B build/examples/tx-prio-inv --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Scheduler/PriorityInversion
cmake --build build/examples/tx-prio-inv

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Scheduler/PriorityInversion
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮高优先级线程都观测到 `med_interfered=1`，且等待时长 `high_wait` 约为 `100ms`（远大于低优先级临界区本身的 20 ms）：
  `[00000100][I][TX_PRIO_INV] round=1 INVERSION! high_wait=100ms med_interfered=1`
- `example_count` 每轮递增 1。

## 注意事项

- 本例为**反面教学演示**；实际工程中使用互斥锁保护高、低优先级共享资源时，几乎总应传入 `TX_INHERIT` 开启优先级继承。
- 信号量（`TX_SEMAPHORE`）没有所有权概念，不支持优先级继承；保护临界资源应优先选用 `TX_MUTEX`。
