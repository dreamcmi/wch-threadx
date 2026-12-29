<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 单一事件标志位示例说明。 -->

# ThreadX 单一事件标志位等待与置位（`ThreadX/EventFlags/SingleFlag`）

## 示例功能

演示 `TX_EVENT_FLAGS_GROUP` 最基础的单一事件位同步：触发线程每 400 ms 通过 `tx_event_flags_set(..., TX_OR)` 置位 `EVT_DATA_READY`（bit 0），高优先级等待线程通过 `tx_event_flags_get(..., TX_OR_CLEAR, ...)` 阻塞等待并在唤醒时原子清除该标志位。

## 主要 API

- `tx_event_flags_create()`
- `tx_event_flags_set()`（`TX_OR`）
- `tx_event_flags_get()`（`TX_OR_CLEAR`）
- `tx_event_flags_info_get()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）

## 硬件要求

无特殊外设要求，建议 RAM ≥ 8 KiB 的单核目标或双核 CH32H417 目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-ef-single --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/EventFlags/SingleFlag
cmake --build build/examples/tx-ef-single

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/EventFlags/SingleFlag
cmake --build --preset dual-release
```

## 预期运行结果

- 每 400 ms 输出一次唤醒与置位日志，`actual=0x00000001` 且清除后 `after_clear=0x00000000`：
  `[00000400][I][TX_EF_SINGLE] woke handled=1 actual=0x00000001 after_clear=0x00000000`
  `[00000400][I][TX_EF_SINGLE] triggered EVT_DATA_READY count=1`
- `example_count` 随唤醒次数递增。

## 注意事项

- 事件标志位是布尔状态位而不是计数器：若在等待线程消费前连续多次置位同一比特，等待线程仅会收到一次唤醒，如需统计触发次数应配合队列或信号量。
- `actual_flags` 输出参数返回的是清除操作**之前**的事件标志组快照。
