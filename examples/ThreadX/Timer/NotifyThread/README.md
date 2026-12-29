<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 定时器通知工作线程示例说明。 -->

# ThreadX 定时器通知工作线程（`ThreadX/Timer/NotifyThread`）

## 示例功能

演示 RTOS 经典的“定时器发信号 + 工作线程延迟处理（Deferred Work）”架构：

- 250 ms 周期软件定时器回调只递增触发计数并调用 `tx_semaphore_put()` 释放信号量。
- 耗时计算、查询信号量积压深度以及串口日志输出全部放到独立工作线程 `worker` 中执行。

这种模式既避免阻塞 ThreadX 系统定时器线程（影响其他软件定时器精度），也天然兼容小容量 WCH 芯片开启 `TX_TIMER_PROCESS_IN_ISR` 的中断上下文约束。

## 主要 API

- `tx_timer_create()`
- `tx_semaphore_create()`
- `tx_semaphore_put()` / `tx_semaphore_get()`
- `tx_semaphore_info_get()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（默认 `1000`）
- 兼容 `TX_TIMER_PROCESS_IN_ISR`

## 硬件要求

无特殊外设要求，支持全部单核（含 2 KiB RAM 目标）及双核目标。本示例同时作为兼容别名 `-DWCH_EXAMPLE=timer` 的默认目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-timer-notify --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Timer/NotifyThread
cmake --build build/examples/tx-timer-notify

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Timer/NotifyThread
cmake --build --preset dual-release
```

## 预期运行结果

- 工作线程每 250 ms 被唤醒一次，输出任务编号、累计触发数、信号量积压数、处理耗时（微秒）与校验摘要：
  `[00000250][I][TX_TMR_NTF] job=1 triggers=1 backlog=0 work=12 us digest=0x...`
- `example_count` 每 250 ms 加 1。

## 注意事项

- 若单次工作线程处理时间偶尔超过定时器周期，计数型信号量会累积未处理次数（`backlog > 0`），不会丢失触发事件。
- 严禁在定时器回调中调用 `tx_thread_sleep()`、`tx_mutex_get()` 或带等待超时的队列/信号量读取函数。
