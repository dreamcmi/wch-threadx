<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 队列超时发送与超时接收示例说明。 -->

# ThreadX 队列超时收发（`ThreadX/Queue/Timeout`）

## 示例功能

演示在 `tx_queue_receive()` 和 `tx_queue_send()` 中使用有限超时（Tick 数），检测超时后的状态码并记录实际等待耗时，随后在超时窗口内恢复正常消息收发：

1. 空队列接收等待 150 ms 超时，验证返回 `TX_QUEUE_EMPTY`；
2. 满队列发送等待 120 ms 超时，验证返回 `TX_QUEUE_FULL`；
3. 排空队列后在 200 ms 窗口内成功接收延迟 40 ms 到达的恢复消息。

## 主要 API

- `tx_queue_create()`
- `tx_queue_send()`（有限 Tick 超时）
- `tx_queue_receive()`（有限 Tick 超时）
- `tx_time_get()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）

## 硬件要求

无特殊外设要求，建议 RAM ≥ 8 KiB 的单核目标或双核 CH32H417 目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-q-tmo --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Queue/Timeout
cmake --build build/examples/tx-q-tmo

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Queue/Timeout
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮日志打印接收超时约 150 ms、发送超时约 120 ms，以及约 40 ms 恢复成功：
  `[00000150][W][TX_Q_TMO] round=1 recv timed out (TX_QUEUE_EMPTY) after 150 ms`
  `[00000270][W][TX_Q_TMO] round=1 send timed out (TX_QUEUE_FULL) after 120 ms`
  `[00000310][I][TX_Q_TMO] round=1 recovered msg=15 in 40 ms`
- `example_count` 每轮递增。

## 注意事项

- Eclipse ThreadX 不定义通用的 `TX_TIMEOUT` 返回值：队列接收超时返回 `TX_QUEUE_EMPTY`，发送超时返回 `TX_QUEUE_FULL`。
- 使用 `example_ms_to_ticks()` 将毫秒换算为 Tick，并用 `example_ticks_elapsed()` 防止 32 位 Tick 计数回绕。
