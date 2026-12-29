<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 多生产者-多消费者并发收发示例说明。 -->

# ThreadX 多生产者-多消费者并发收发（`ThreadX/Queue/MultiProducerConsumer`）

## 示例功能

演示多生产者-多消费者（MPMC）模式：2 个生产者线程（`P0` 每 180 ms、`P1` 每 250 ms）并发向同一条 `TX_QUEUE` 写入携带来源标识 `producer_id` 的消息，2 个同优先级消费者线程（`C0`、`C1`）并发拉取并处理消息，通过带优先级继承的 `TX_MUTEX` 安全统计各生产者与各消费者的分布计数。

## 主要 API

- `tx_queue_create()`
- `tx_queue_send()`
- `tx_queue_receive()`
- `tx_mutex_create()` / `tx_mutex_get()` / `tx_mutex_put()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）

## 硬件要求

无特殊外设要求，建议 RAM ≥ 16 KiB 的单核目标或双核 CH32H417 目标（含 4 个应用线程）。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-q-mpmc --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Queue/MultiProducerConsumer
cmake --build build/examples/tx-q-mpmc

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Queue/MultiProducerConsumer
cmake --build --preset dual-release
```

## 预期运行结果

- 每处理 4 条消息输出一次来源与消费者分布统计，`P0 + P1 == C0 + C1 == total`：
  `[00000410][I][TX_Q_MPMC] total=4 from(P0=2,P1=2) by(C0=2,C1=2) last=(2,2)`
- `example_count` 随总消费条数持续增长。

## 注意事项

- 在多消费者场景下，同一生产者发出的相邻消息可能被不同消费者并行处理，因此完成顺序不保证严格递增，设计业务时需注意乱序容忍或按流分队列。
- `TX_QUEUE` 自身是线程安全的，但消息外的共享统计结构仍需使用互斥锁保护。
