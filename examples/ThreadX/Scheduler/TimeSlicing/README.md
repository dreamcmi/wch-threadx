<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 时间片轮转调度示例说明。 -->

# ThreadX 时间片轮转调度（`ThreadX/Scheduler/TimeSlicing`）

## 示例功能

创建两个同优先级（`TX_EX_PRIO_MEDIUM`）且均配置 20 ms 时间片（`time_slice > 0`）的工作线程。在 140 ms 的并发运行窗口内，两线程均不调用 `tx_thread_sleep()` 或 `tx_thread_relinquish()`，完全依靠 ThreadX 系统节拍耗尽时间片后自动轮转切换，再由高优先级观测线程核验二者的 `run_count` 增量与工作量均公平增长。

## 主要 API

- `tx_thread_create()`（配置非零 `time_slice`）
- `tx_thread_info_get()`（读取 `run_count`）
- `tx_semaphore_create()` / `tx_semaphore_get()` / `tx_semaphore_put()`
- `tx_thread_sleep()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）
- 不得定义 `TX_NO_TIMER`（时间片依赖系统节拍递减）

## 硬件要求

无特殊外设要求，支持全部单核及双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-timeslice --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Scheduler/TimeSlicing
cmake --build build/examples/tx-timeslice

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Scheduler/TimeSlicing
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮在 140 ms 窗口内，A 与 B 各自获得约 3 ~ 4 次时间片调度且工作量接近 1:1：
  `[00000200][I][TX_TIMESLICE] round=1 A(runs=+4 work=128400) B(runs=+3 work=96300)`
- `example_count` 每轮递增 1。

## 注意事项

- 时间片轮转**仅在同优先级**且处于就绪态的线程之间生效；更高优先级线程就绪仍会立即抢占，无需等待当前时间片用完。
- 时间片设置过小会增加上下文切换开销；不需要同优先级轮转时推荐传 `TX_NO_TIME_SLICE`（`0`）。
