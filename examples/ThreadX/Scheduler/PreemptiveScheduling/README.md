<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 抢占式调度示例说明。 -->

# ThreadX 抢占式调度（`ThreadX/Scheduler/PreemptiveScheduling`）

## 示例功能

演示 ThreadX 基于优先级的抢占式调度行为：低优先级线程正在连续执行 120 ms 的 CPU 密集计算期间，高优先级线程休眠 40 ms 到期就绪，系统节拍中断退出时立即保存低优先级线程现场并切换到高优先级线程；待高优先级线程重新阻塞后，低优先级线程从被打断点无缝继续运行。

## 主要 API

- `tx_thread_create()`
- `tx_thread_sleep()`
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
cmake -G Ninja -B build/examples/tx-preempt --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Scheduler/PreemptiveScheduling
cmake --build build/examples/tx-preempt

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Scheduler/PreemptiveScheduling
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮先打印高优先级线程在低优先级任务中途抢占成功的日志，随后打印低优先级线程恢复并完成本轮工作的日志（`preempted_at < total_iters`）：
  `[00000040][I][TX_PREEMPT] HIGH preempted LOW mid-work! count=1 low_iter=15420 tick=40`
  `[00000120][I][TX_PREEMPT] LOW round=1 finished total_iters=46210 (preempted_at=15420)`
- `example_count` 每轮递增 1。

## 注意事项

- 当高、低优先级线程的 `preempt_threshold` 与各自 `priority` 相等时，任何更高优先级线程就绪都会触发立即抢占。
- 本例低优先级线程中的时间循环仅用于模拟 CPU 密集计算，不作为线程间同步手段。
