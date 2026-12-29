<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 信号量超时等待与恢复示例说明。 -->

# ThreadX 信号量超时等待与恢复（`ThreadX/Semaphore/Timeout`）

## 示例功能

演示 `tx_semaphore_get()` 的有限超时等待与超时恢复策略：请求线程固定以 120 ms 超时等待应答信号量；奇数轮应答在 50 ms 内到达返回 `TX_SUCCESS`，偶数轮应答延迟 220 ms 触发超时返回 `TX_NO_INSTANCE`，随后演示如何在迟到应答到达后用 `TX_NO_WAIT` 排空过期令牌，避免污染后续事务。

## 主要 API

- `tx_semaphore_create()`
- `tx_semaphore_get()`（带 Tick 超时与 `TX_NO_WAIT` 排空）
- `tx_semaphore_put()`
- `tx_time_get()` / `example_ms_to_ticks()`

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
cmake -G Ninja -B build/examples/tx-sem-tmo --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Semaphore/Timeout
cmake --build build/examples/tx-sem-tmo

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Semaphore/Timeout
cmake --build --preset dual-release
```

## 预期运行结果

- 奇偶轮交替输出按时成功日志与超时恢复排空告警：
  `[00000080][I][TX_SEM_TMO] round=1 ON-TIME status=TX_SUCCESS wait=50ms ok=1 tmo=0`
  `[00000550][W][TX_SEM_TMO] round=2 TIMEOUT status=TX_NO_INSTANCE wait=120ms drained_stale=1 tmo=1`
- `example_count` 每轮递增 1。

## 注意事项

- 信号量超时和 `TX_NO_WAIT` 失败均返回 `TX_NO_INSTANCE`（而互斥量返回 `TX_NOT_AVAILABLE`）。
- 通信协议或外设 DMA 驱动中发生信号量超时后，若远端或硬件稍后仍执行了 `tx_semaphore_put()`，必须在新一次事务开始前排空残留计数或改用带序号的消息队列，否则下一次请求会立即误读到迟到的旧通知。
