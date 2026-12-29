<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 经典单生产者-单消费者模型示例说明。 -->

# ThreadX 单生产者-单消费者模型（`ThreadX/Queue/ProducerConsumer`）

## 示例功能

演示经典的单生产者-单消费者（SPSC）异步解耦模型：生产者每 240 ms 突发写入 3 条任务项，消费者以每条 60 ms 的节奏持续消费并验证 FIFO 连续性，同时打印端到端延迟与队列当前积压深度（`backlog`）。

## 主要 API

- `tx_queue_create()`
- `tx_queue_send()`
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
cmake -G Ninja -B build/examples/tx-q-pc --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Queue/ProducerConsumer
cmake --build build/examples/tx-q-pc

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Queue/ProducerConsumer
cmake --build --preset dual-release
```

## 预期运行结果

- 每批 3 条消息突发现场进入队列，随后每隔约 60 ms 消费一条，`backlog` 从 `2 -> 1 -> 0` 回落：
  `[00000060][I][TX_Q_PC] consumed id=1 total_latency=60 ms backlog=2`
  `[00000120][I][TX_Q_PC] consumed id=2 total_latency=120 ms backlog=1`
  `[00000180][I][TX_Q_PC] consumed id=3 total_latency=180 ms backlog=0`

## 注意事项

- 队列容量须覆盖峰值突发长度；当平均消费速率长期低于生产速率时，队列最终会满并使生产者进入阻塞背压状态。
- 本示例同时兼容历史别名 `-DWCH_EXAMPLE=queue`。
