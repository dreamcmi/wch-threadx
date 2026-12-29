<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 互斥量超时等待示例说明。 -->

# ThreadX 互斥量超时等待（`ThreadX/Mutex/Timeout`）

## 示例功能

演示 `tx_mutex_get()` 的有限超时等待与降级处理：请求线程以固定 120 ms 超时等待已被持有的互斥量；奇数轮持锁线程仅持有 50 ms，请求线程成功获取返回 `TX_SUCCESS`；偶数轮持锁线程持有 220 ms，请求线程在 120 ms 时返回 `TX_NOT_AVAILABLE` 并安全走降级逻辑，不误释放他人持有的锁。

## 主要 API

- `tx_mutex_create()`
- `tx_mutex_get()`（带 Tick 超时）
- `tx_mutex_put()`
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
cmake -G Ninja -B build/examples/tx-mtx-tmo --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Mutex/Timeout
cmake --build build/examples/tx-mtx-tmo

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Mutex/Timeout
cmake --build --preset dual-release
```

## 预期运行结果

- 奇偶轮交替输出成功获取日志与超时降级告警：
  `[00000080][I][TX_MTX_TMO] round=1 ACQUIRED status=TX_SUCCESS wait=50ms ok=1 tmo=0`
  `[00000450][W][TX_MTX_TMO] round=2 TIMEOUT status=TX_NOT_AVAILABLE wait=120ms fallback_handled tmo=1`
- `example_count` 每轮递增 1。

## 注意事项

- 互斥量超时返回的状态码是 `TX_NOT_AVAILABLE`（而信号量超时返回 `TX_NO_INSTANCE`）。
- 当 `tx_mutex_get()` 返回 `TX_NOT_AVAILABLE` 时，当前线程并未获得所有权，**绝不能**在清理分支调用 `tx_mutex_put()`。
- 若使用 `TX_INHERIT` 且高优先级等待线程因超时放弃等待，内核会自动重新计算并回落持锁线程的继承优先级。
