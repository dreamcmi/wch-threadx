<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 线程休眠与同优先级主动让出示例说明。 -->

# ThreadX 线程休眠与主动让出（`ThreadX/Thread/SleepRelinquish`）

## 示例功能

对比 `tx_thread_relinquish()` 与 `tx_thread_sleep()` 的调度语义：两个同优先级且关闭时间片（`TX_NO_TIME_SLICE`）的线程先通过 `tx_thread_relinquish()` 完成多轮协作切换，再调用 `tx_thread_sleep()` 挂起自身，使低优先级汇总线程得以执行并输出切换统计。

## 主要 API

- `tx_thread_create()`
- `tx_thread_relinquish()`
- `tx_thread_sleep()`
- `tx_event_flags_set()` 和 `tx_event_flags_get()`（用两个启动位同步每轮起点）

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）
- `TX_ENABLE_STACK_CHECKING`（可选，本仓默认开启）

## 硬件要求

无特殊外设要求，支持全部单核及双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-sleep-rel --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Thread/SleepRelinquish
cmake --build build/examples/tx-sleep-rel

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Thread/SleepRelinquish
cmake --build --preset dual-release
```

## 预期运行结果

- 低优先级 `reporter` 每轮清除上一轮的同伴编号，再同时释放两个启动位。A 和 B 各走 3 步，连续 6 步之间恰好交接 5 次。双方休眠后，汇总线程校验并打印累计步数与交接次数，再休眠 300 ms。跨轮唤醒不算主动交接。
  `[00000000][I][TX_SLEEP_REL] round=1 peerA=3 peerB=3 handoffs=5`
  `[00000300][I][TX_SLEEP_REL] round=2 peerA=6 peerB=6 handoffs=10`
- `example_count` 每轮递增 1。

## 注意事项

- `tx_thread_relinquish()` 不会阻塞当前线程，也**不会**把 CPU 让给更低优先级的线程；若无其他同优先级就绪线程，它会立即返回当前线程继续运行。
- 需要把 CPU 让给低优先级线程或空闲态时，必须使用 `tx_thread_sleep()` 或等待内核同步对象。
