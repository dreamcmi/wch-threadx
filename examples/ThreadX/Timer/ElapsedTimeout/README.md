<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 耗时统计与递减剩余超时计算示例说明。 -->

# ThreadX 耗时统计与递减剩余超时（`ThreadX/Timer/ElapsedTimeout`）

## 示例功能

演示多步骤阻塞通信中如何正确管理“总超时预算（Total Deadline Budget）”：

- 接收线程为每轮 3 分片接收设定固定总超时预算 `450 ms`，记录起点 `start_tick`。
- 每次调用 `tx_queue_receive()` 前，使用 `example_timeout_remaining(start_tick, now, budget)` 动态计算剩余节拍作为 `wait_option`，避免每次阻塞都重设完整 450 ms 造成总超时膨胀至 1350 ms。
- 每个分片都校验轮号低 16 位（从 0 开始）与片号（从 1 开始）。奇数轮每 100 ms 发一片，要求在 300 ms 至 450 ms 之前收齐 3 片。偶数轮每 200 ms 发一片，要求恰好收到前 2 片，并在总预算 450 ms 处超时。

## 主要 API

- `tx_time_get()`
- `example_ticks_elapsed()`
- `example_timeout_remaining()`
- `example_timeout_expired()`
- `tx_queue_receive()` / `tx_queue_flush()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（默认 `1000`）

## 硬件要求

无特殊外设要求，支持全部单核及双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-timer-timeout --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Timer/ElapsedTimeout
cmake --build build/examples/tx-timer-timeout

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Timer/ElapsedTimeout
cmake --build --preset dual-release
```

## 预期运行结果

- 奇偶轮交替输出成功与精确超时结果，总耗时始终控制在预算内：
  `[00000300][I][TX_TIMEOUT] round=1 gap=100 ms recv=3/3 timeout=0 elapsed=300 ms`
  `[00001050][I][TX_TIMEOUT] round=2 gap=200 ms recv=2/3 timeout=1 elapsed=450 ms`

## 注意事项

- 在 `remaining == 0` 时应直接判定超时退出，切勿将 `0`（即 `TX_NO_WAIT`）误当作持续阻塞，或在无符号下溢后传入接近 `0xFFFFFFFF`（`TX_WAIT_FOREVER`）的错误超时值。
