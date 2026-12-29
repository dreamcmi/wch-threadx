<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 队列清空示例说明。 -->

# ThreadX 队列清空（`ThreadX/Queue/Flush`）

## 示例功能

演示 `tx_queue_flush()` 在队列积压且有发送者挂起时的官方行为：高优先级生产者填满 4 个槽位后阻塞在第 5 条发送上，控制线程调用 `tx_queue_flush()` 一次性丢弃全部积压消息及等待发送的数据，并唤醒挂起中的生产者线程，最后验证队列已空且可继续正常使用。

## 主要 API

- `tx_queue_create()`
- `tx_queue_send()`
- `tx_queue_flush()`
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
cmake -G Ninja -B build/examples/tx-q-flush --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Queue/Flush
cmake --build build/examples/tx-q-flush

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Queue/Flush
cmake --build --preset dual-release
```

## 预期运行结果

- 每 450 ms 打印清空前积压 4 条且挂起 1 个线程、生产者被唤醒以及清空后验证通过的日志：
  `[00000000][I][TX_Q_FLUSH] round=1 before flush: enqueued=4 suspended=1`
  `[00000000][I][TX_Q_FLUSH] round=1 producer resumed by flush (woken=1)`
  `[00000000][I][TX_Q_FLUSH] round=1 after flush: empty & verified fresh=0x5a000001`

## 注意事项

- 在 Eclipse ThreadX 中，`tx_queue_flush()` 仅对非空队列生效，唤醒的是因**队列满**而挂起在 `tx_queue_send()` 上的线程（返回 `TX_SUCCESS` 且其待发消息也会被丢弃）；因队列空而挂起在 `tx_queue_receive()` 上的线程不会被 `tx_queue_flush()` 唤醒。
- 若队列中存放的是动态内存或块池指针，直接调用 `tx_queue_flush()` 会导致指针丢失与内存泄漏；此时应先循环 `tx_queue_receive(..., TX_NO_WAIT)` 取出指针并逐一释放。
