<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 多事件位 AND 组合等待示例说明。 -->

# ThreadX 多事件位 AND 组合等待（`ThreadX/EventFlags/MultiFlagAnd`）

## 示例功能

演示 `tx_event_flags_get()` 的 `TX_AND` 全条件组合等待语义：两个传感器线程在 120 ms、240 ms、360 ms 依次置位 `EVT_TEMP_OK`、`EVT_HUMI_OK`、`EVT_PRES_OK` 三个标志位；汇总线程以 `TX_AND` 等待 `EVT_ALL_SENSORS`，前两个标志到达时继续阻塞，直到第 3 个标志补齐才立即唤醒，随后使用 `tx_event_flags_set(..., ~EVT_ALL_SENSORS, TX_AND)` 清除目标位。

## 主要 API

- `tx_event_flags_create()`
- `tx_event_flags_set()`（`TX_OR` 置位 / `TX_AND` 掩码清除）
- `tx_event_flags_get()`（`TX_AND`）

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）

## 硬件要求

无特殊外设要求，建议 RAM ≥ 16 KiB 的单核目标或双核 CH32H417 目标（含 3 个应用线程）。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-ef-and --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/EventFlags/MultiFlagAnd
cmake --build build/examples/tx-ef-and

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/EventFlags/MultiFlagAnd
cmake --build --preset dual-release
```

## 预期运行结果

- 三个标志按序到达，汇总线程约在 360 ms 处一次性唤醒：
  `[00000120][I][TX_EF_AND] sensor A set TEMP (1/3)`
  `[00000240][I][TX_EF_AND] sensor A set HUMI (2/3)`
  `[00000360][I][TX_EF_AND] round=1 ALL 3 sensors ready (flags=0x00000007) in 360 ms`
  `[00000360][I][TX_EF_AND] sensor B set PRES (3/3)`

## 注意事项

- 在 `tx_event_flags_set()` 中，`TX_OR` 用于将指定位置 1，`TX_AND` 用于按位与掩码清零（传入 `~mask` 即可只清除 `mask` 中的位）。
- 若无需在多个等待线程间共享同一事件状态，工程中通常优先使用 `TX_AND_CLEAR`，以避免 `TX_AND` 与手动清零之间出现并发窗口。
