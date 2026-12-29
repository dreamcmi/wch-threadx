<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 线程信息获取示例说明。 -->

# ThreadX 线程信息获取（`ThreadX/Thread/InfoGet`）

## 示例功能

演示使用 `tx_thread_identify()` 获取当前线程控制块指针，并通过 `tx_thread_info_get()` 的 `next_thread` 输出参数沿已创建线程环形链表遍历系统中全部线程，实时读取并打印名称、运行状态、累计调度次数（`run_count`）、用户优先级、抢占阈值与时间片。

## 主要 API

- `tx_thread_identify()`
- `tx_thread_info_get()`
- `tx_thread_create()`
- `tx_semaphore_create()` / `tx_semaphore_get()` / `tx_semaphore_put()`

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
cmake -G Ninja -B build/examples/tx-info-get --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Thread/InfoGet
cmake --build build/examples/tx-info-get

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Thread/InfoGet
cmake --build --preset dual-release
```

## 预期运行结果

- 每 500 ms 输出一轮所有已创建线程的快照（含内核定时器线程，若未开启 `TX_TIMER_PROCESS_IN_ISR`）：
  `[00000050][I][TX_INFO_GET] === round=1 thread snapshot ===`
  `[00000050][I][TX_INFO_GET]   name=inspector state=READY runs=2 prio=6 th=6 slice=0`
  `[00000050][I][TX_INFO_GET]   name=sleeper state=SLEEP runs=1 prio=10 th=10 slice=10`
  `[00000050][I][TX_INFO_GET]   name=waiter state=SEMAPHORE_SUSP runs=1 prio=14 th=14 slice=0`
- `example_count` 每轮递增 1。

## 注意事项

- `tx_thread_info_get()` 返回的 `priority` 字段是线程配置的**用户基础优先级**（`tx_thread_user_priority`），而非互斥量优先级继承期间的临时有效优先级。
- 遍历 `next_thread` 时应以起点控制块作为环形终止条件并设置上限计数，避免其他线程在遍历期间被删除导致死循环。
