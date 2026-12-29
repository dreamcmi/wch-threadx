<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 队列满/空边界处理与紧急插队示例说明。 -->

# ThreadX 队列满/空边界与紧急消息插队（`ThreadX/Queue/FullEmptyHandling`）

## 示例功能

演示消息队列的空边界（`TX_QUEUE_EMPTY`）、满边界（`TX_QUEUE_FULL`）检测，以及使用 `tx_queue_front_send()` 将紧急消息插入队列头部实现优先消费，同时保持其余普通消息的 FIFO 顺序。

## 主要 API

- `tx_queue_create()`
- `tx_queue_send()`
- `tx_queue_front_send()`
- `tx_queue_receive()`
- `tx_queue_info_get()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）

## 硬件要求

无特殊外设要求，建议 RAM ≥ 8 KiB 的单核目标或双核 CH32H417 目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-q-front --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Queue/FullEmptyHandling
cmake --build build/examples/tx-q-front

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Queue/FullEmptyHandling
cmake --build --preset dual-release
```

## 预期运行结果

- 生产者写入 3 条普通消息后再插队 1 条紧急消息，满队列时的第 5/6 次写入均返回 `TX_QUEUE_FULL`；
- 消费者最先取到 `URGENT` 消息，随后依次按 FIFO 取到 3 条普通消息并回到空队列状态：
  `[00000000][I][TX_Q_FRONT] round=1 queued 3 normal + 1 urgent; full drops=2`
  `[00000050][I][TX_Q_FRONT] round=1 1st recv URGENT seq=19`
  `[00000050][I][TX_Q_FRONT] round=1 drained 3 normal in FIFO order, queue empty again`

## 注意事项

- `tx_queue_front_send()` 同样受队列总容量限制：若队列已满且未预留空位，非阻塞调用也会返回 `TX_QUEUE_FULL`。
- 实际工程中若需保证紧急告警永远可入队，可为普通消息设置水位上限（例如留出 1 个保留槽），或使用独立的紧急队列。
