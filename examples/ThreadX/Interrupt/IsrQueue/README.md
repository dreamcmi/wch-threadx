<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 中断发送消息到队列示例说明。 -->

# ThreadX 中断发送消息到队列（`ThreadX/Interrupt/IsrQueue`）

## 示例功能

演示如何在真实硬件 PFIC 软中断中通过 `tx_queue_send(..., TX_NO_WAIT)` 将结构化消息（2 个 `ULONG`：序号 + 数据负载）投递给线程安全缓冲队列：

- 触发线程故意设在高于消费线程的优先级，每 300 ms 连续触发两次软中断，模拟消费线程尚未及时调度前的突发数据入队场景。
- 队列按 FIFO 顺序缓存多条 ISR 消息，消费线程逐条取出并校验序号连续性与零丢包。

## 主要 API

- `example_platform_irq_register()` / `example_platform_irq_trigger()`
- `tx_queue_send(..., TX_NO_WAIT)`（ISR 上下文）
- `tx_queue_receive()` / `tx_queue_info_get()`

## 依赖组件

- ThreadX
- 平台软中断向量（`WCH_EXAMPLE_SWI`）

## 必要配置宏

- `WCH_EXAMPLE_SWI`（由 `cmake/examples.cmake` 自动启用）

## 硬件要求

支持全部 WCH 青稞单核及双核目标，使用片内 PFIC IRQ 14 软中断。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-isr-queue --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Interrupt/IsrQueue
cmake --build build/examples/tx-isr-queue

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Interrupt/IsrQueue
cmake --build --preset dual-release
```

## 预期运行结果

- 每 300 ms 成对消费两条连续序号的突发消息，第一条出队时可见队列中尚存 1 条缓冲消息（`enq=1`）：
  `[00000300][I][TX_ISR_Q] recv=1 seq=1 payload=0xA001 enq=1 isr_sent=2 drop=0`
  `[00000300][I][TX_ISR_Q] recv=2 seq=2 payload=0xA002 enq=0 isr_sent=2 drop=0`

## 注意事项

- 在 ISR 中调用 `tx_queue_send()` 必须传入 `TX_NO_WAIT`，并主动处理 `TX_QUEUE_FULL`（计数丢弃或覆写统计），切勿断言或阻塞。
- 队列消息以值拷贝方式写入队列存储区，因此在 ISR 局部变量上构造消息并在调用返回后释放栈帧是完全安全的。
