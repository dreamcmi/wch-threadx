<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 队列阻塞与非阻塞收发对比示例说明。 -->

# ThreadX 队列阻塞与非阻塞收发对比（`ThreadX/Queue/BlockingNonBlocking`）

## 示例功能

在同一条容量为 4 的队列上分四个阶段循环对比非阻塞与阻塞收发行为：

1. 空队列调用 `tx_queue_receive(..., TX_NO_WAIT)`，立即返回 `TX_QUEUE_EMPTY`；
2. 写满队列后调用 `tx_queue_send(..., TX_NO_WAIT)`，立即返回 `TX_QUEUE_FULL`；
3. 满队列调用 `tx_queue_send(..., TX_WAIT_FOREVER)`，发送线程挂起等待，待消费者取走首条消息后内核自动把挂起消息写入队尾并唤醒发送者；
4. 空队列调用 `tx_queue_receive(..., TX_WAIT_FOREVER)`，接收线程挂起直至新消息到达。

## 主要 API

- `tx_queue_create()`
- `tx_queue_send()`（`TX_NO_WAIT` / `TX_WAIT_FOREVER`）
- `tx_queue_receive()`（`TX_NO_WAIT` / `TX_WAIT_FOREVER`）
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
cmake -G Ninja -B build/examples/tx-q-mode --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Queue/BlockingNonBlocking
cmake --build build/examples/tx-q-mode

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Queue/BlockingNonBlocking
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮依次打印 `TX_QUEUE_EMPTY`、`TX_QUEUE_FULL`、阻塞发送唤醒和阻塞接收唤醒日志：
  `[00000000][I][TX_Q_MODE] round=1 non-blocking recv on empty -> TX_QUEUE_EMPTY`
  `[00000000][I][TX_Q_MODE] round=1 non-blocking send on full -> TX_QUEUE_FULL`
  `[00000050][I][TX_Q_MODE] round=1 blocking send resumed`
  `[00000130][I][TX_Q_MODE] round=1 blocking recv got wakeup msg=105`
- `example_count` 每轮加 1。

## 注意事项

- 在中断服务程序（ISR）或定时器回调中只能传入 `TX_NO_WAIT`，严禁使用 `TX_WAIT_FOREVER` 或有限超时。
- 当队列满且有线程阻塞发送时，调用 `tx_queue_receive()` 取走 1 条消息会立即把等待线程的数据填入队列并唤醒之，因此队列仍保持满状态直到继续读取。
