<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 基础消息队列示例说明。 -->

# ThreadX 基础消息队列（`ThreadX/Queue/Basic`）

## 示例功能

演示 Eclipse ThreadX 消息队列（`TX_QUEUE`）的基础使用流程：静态创建容量为 8 条 `TX_1_ULONG` 消息的队列，发送线程每 400 ms 发送一条递增序号消息，高优先级接收线程阻塞读取、校验序号连续性并通过 `tx_queue_info_get()` 查看当前排队数与剩余槽位数。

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
cmake -G Ninja -B build/examples/tx-q-basic --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Queue/Basic
cmake --build build/examples/tx-q-basic

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Queue/Basic
cmake --build --preset dual-release
```

## 预期运行结果

- 每 400 ms 发送与接收各输出一条日志，序号严格递增：
  `[00000000][I][TX_Q_BASIC] recv seq=1 enqueued=0 avail=8`
  `[00000000][I][TX_Q_BASIC] sent seq=1`
- `example_count` 随接收消息数递增。

## 注意事项

- `tx_queue_create()` 的 `message_size` 单位是 32 位 `ULONG`（`TX_1_ULONG`~`TX_16_ULONG`），而 `queue_size` 单位是字节。
- `tx_queue_send()` 与 `tx_queue_receive()` 均为值拷贝语义，传入的源/目的缓冲区地址须按 `ULONG` 对齐。
