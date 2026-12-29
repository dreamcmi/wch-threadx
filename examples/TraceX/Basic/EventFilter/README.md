<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief TraceX 事件过滤与恢复示例说明。 -->

# TraceX 事件过滤与恢复（`TraceX/Basic/EventFilter`）

## 示例功能

在片内 RAM 有限的 MCU 上，高频内核调用（例如频繁 `tx_time_get()` 或特定原语）会迅速冲刷掉环形缓冲区中的关键历史事件。本示例分三个阶段演示如何用 `tx_trace_event_filter()` 与 `tx_trace_event_unfilter()` 按位屏蔽/恢复事件类别：

1. **阶段 1（全量记录）**：不过滤，验证信号量（`sem`）、队列（`q`）与时间查询（`time`）均被捕获。
2. **阶段 2（屏蔽过滤）**：过滤 `TX_TRACE_SEMAPHORE_EVENTS | TX_TRACE_TIME_EVENTS`，验证信号量与时间事件计数降为 `0`，而队列事件完整保留。
3. **阶段 3（按需恢复）**：通过 `tx_trace_event_unfilter(TX_TRACE_SEMAPHORE_EVENTS)` 仅恢复信号量事件，验证信号量重新记录且时间查询仍保持屏蔽。

## 主要 API

- `tx_trace_event_filter()`
- `tx_trace_event_unfilter()`
- 过滤位宏：`TX_TRACE_ALL_EVENTS`、`TX_TRACE_INTERNAL_EVENTS`、`TX_TRACE_SEMAPHORE_EVENTS`、`TX_TRACE_QUEUE_EVENTS`、`TX_TRACE_TIME_EVENTS`、`TX_TRACE_USER_EVENTS` 等

## 依赖组件

- ThreadX（开启 `TX_ENABLE_EVENT_TRACE`）

## 必要配置宏

- `TX_ENABLE_EVENT_TRACE`（自动启用）

## 硬件要求

建议 RAM `>= 8 KiB` 的单核或双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/trx-filter --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=TraceX/Basic/EventFilter
cmake --build build/examples/trx-filter

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=TraceX/Basic/EventFilter
cmake --build --preset dual-release
```

## 预期运行结果

- 每秒输出三阶段精确事件统计对照：
  ```text
  [00000010][I][TRX_FLT] round=1 P1(all): sem=8 q=8 time=4
  [00000010][I][TRX_FLT] round=1 P2(flt): sem=0 q=8 time=0
  [00000010][I][TRX_FLT] round=1 P3(unf): sem=8 q=8 time=0
  ```

## 注意事项

- 每次重新调用 `tx_trace_enable()` 时，ThreadX 会把内部过滤位重置为全启用（`0xFFFFFFFF`），因此应在 `tx_trace_enable()` 之后再设置过滤掩码。
- 若希望极大延长小 RAM 芯片的时间跨度，可过滤掉高频内部中断事件（`TX_TRACE_INTERNAL_EVENTS`），但请注意这会同时关闭线程恢复/挂起与 ISR 进出记录。
