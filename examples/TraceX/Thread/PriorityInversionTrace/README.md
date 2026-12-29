<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief TraceX 优先级反转与优先级继承对比分析示例说明。 -->

# TraceX 优先级反转与继承分析（`TraceX/Thread/PriorityInversionTrace`）

## 示例功能

在同一份 `.trx` 追踪快照中依次对比**无优先级继承**（`TX_NO_INHERIT`）与**启用优先级继承**（`TX_INHERIT`）两种互斥量行为，通过用户事件标签（`4136` / `4137` / `4138`）标出阶段分界与高优先级线程获取锁的时刻：

1. **阶段 0（`TX_NO_INHERIT`）**：`low_t` 持锁 3 ms 期间，`high_t` 阻塞等待该锁，此时无关的 `med_t`（8 ms CPU 负载）抢占 `low_t`，导致 `high_t` 被迫等待约 `11 ms`（出现红色优先级反转窗口）。
2. **阶段 1（`TX_INHERIT`）**：`high_t` 阻塞时内核自动将 `low_t` 临时提升至高优先级，`med_t` 无法抢占，`low_t` 在约 `3 ms` 内释放锁，`high_t` 立即执行。

## 主要 API

- `tx_mutex_create(..., TX_NO_INHERIT)` / `tx_mutex_create(..., TX_INHERIT)`
- `tx_trace_enable()` / `tx_trace_disable()`
- `tx_trace_user_event_insert()`

## 依赖组件

- ThreadX（开启 `TX_ENABLE_EVENT_TRACE`）

## 必要配置宏

- `TX_ENABLE_EVENT_TRACE`（自动启用）

## 硬件要求

建议 RAM `>= 16 KiB` 的单核或双核目标。CH32H417 和 RAM 至少 32 KiB 的单核目标使用 8 KiB 缓冲记录完整调度过程。更小的单核目标沿用[公共缓冲区](../../common/tracex_example_common.h)，滤除内部事件与信号量记录，保留两阶段的互斥量操作与打点。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/trx-pinv --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=TraceX/Thread/PriorityInversionTrace
cmake --build build/examples/trx-pinv

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=TraceX/Thread/PriorityInversionTrace
cmake --build --preset dual-release
```

## 预期运行结果

- 日志直观对比两阶段高优先级线程的实测等待耗时（`NO_INHERIT` 显著大于 `INHERIT`）：
  `[00000025][I][TRX_PINV] round=1 high_wait: NO_INHERIT=11012 us vs INHERIT=3005 us (mtx_ev=8)`
- 每轮冻结后核对两个阶段各有 1 个阶段起点、1 个获锁标记和各自互斥量的 2 次获取、2 次释放，合计 8 个互斥量事件。
- 采集完整调度轨迹时，可在 PC 端 TraceX GUI 中查看 **View → Priority Inversions**。小容量目标只保留部分轨迹，可按阶段标记与实测等待时间对照。

## 注意事项

- 优先级继承可有效避免无界优先级反转，但仍建议尽量缩短持锁临界区长度，避免在持锁期间阻塞或休眠。
