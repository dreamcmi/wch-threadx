<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 互斥量基础加锁与解锁示例说明。 -->

# ThreadX 互斥量基础用法（`ThreadX/Mutex/Basic`）

## 示例功能

演示 `TX_MUTEX` 的基础创建、加锁、解锁及所有权约束：首先验证未持有锁时调用 `tx_mutex_put()` 返回 `TX_NOT_OWNED`，随后两个工作线程反复竞争同一互斥量，在持锁期间故意休眠 60 ms 制造并发冲突，断言任意时刻临界区内仅有一个线程执行且共享序号未被篡改。

## 主要 API

- `tx_mutex_create()`
- `tx_mutex_get()`
- `tx_mutex_put()`
- `tx_thread_sleep()`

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
cmake -G Ninja -B build/examples/tx-mtx-basic --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Mutex/Basic
cmake --build build/examples/tx-mtx-basic

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Mutex/Basic
cmake --build --preset dual-release
```

## 预期运行结果

- 启动时先确认未持有解锁返回 `TX_NOT_OWNED`，随后两个线程串行交替完成临界区操作且 `seq` 严格递增：
  `[00000000][I][TX_MTX_BASIC] basic mutex demo started (unowned put -> TX_NOT_OWNED verified)`
  `[00000060][I][TX_MTX_BASIC] worker=1 critical section done seq=1`
  `[00000120][I][TX_MTX_BASIC] worker=2 critical section done seq=2`
- `example_count` 随共享序号递增。

## 注意事项

- 互斥量具有严格的**线程所有权**概念，因此**绝不能在 ISR 中调用** `tx_mutex_get()` 或 `tx_mutex_put()`（ISR 与线程同步请使用信号量或事件标志组）。
- 加锁与解锁必须成对执行，所有提前 `return` 的错误分支都应保证释放已持有的互斥量。
