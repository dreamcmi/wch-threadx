<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 事件标志组超时等待示例说明。 -->

# ThreadX 事件标志组超时等待（`ThreadX/EventFlags/Timeout`）

## 示例功能

演示 `tx_event_flags_get()` 的有限 Tick 超时等待与降级恢复流程：等待线程每轮发起请求后带 150 ms 超时等待 `EVT_ACK`；奇数轮模拟外设无应答，触发并验证 `TX_NO_EVENTS` 超时分支；偶数轮应答线程在 50 ms 后置位 `EVT_ACK`，验证按时唤醒分支。

## 主要 API

- `tx_event_flags_create()`
- `tx_event_flags_set()`
- `tx_event_flags_get()`（有限 Tick 超时，返回 `TX_NO_EVENTS`）

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）

## 硬件要求

无特殊外设要求，建议 RAM ≥ 8 KiB 的单核目标或双核 CH32H417 目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-ef-tmo --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/EventFlags/Timeout
cmake --build build/examples/tx-ef-tmo

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/EventFlags/Timeout
cmake --build --preset dual-release
```

## 预期运行结果

- 奇数轮日志报告约 150 ms 后超时返回 `TX_NO_EVENTS`，偶数轮约 50 ms 正常唤醒：
  `[00000000][W][TX_EF_TMO] req=1 simulated no-response`
  `[00000150][W][TX_EF_TMO] cycle=1 wait timed out (TX_NO_EVENTS) in 150 ms (timeouts=1)`
  `[00000450][I][TX_EF_TMO] cycle=2 got EVT_ACK in 50 ms (ok=1)`

## 注意事项

- 事件标志组超时与非阻塞未就绪均返回 `TX_NO_EVENTS`，超时分支中不得假定 `actual_flags` 满足请求条件。
- 发起带超时的请求-应答前，建议先清除上次可能晚到的陈旧应答位（`tx_event_flags_set(..., ~EVT_ACK, TX_AND)`），防止“迟到应答”误唤醒下一轮等待。
