<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 周期软件定时器示例说明。 -->

# ThreadX 周期软件定时器（`ThreadX/Timer/Periodic`）

## 示例功能

演示 `reschedule_ticks > 0` 的周期软件定时器：每 200 ms 自动重新装填并触发回调，回调记录相邻触发时间间隔后通过信号量唤醒监控线程打印运行状态与剩余节拍。

## 主要 API

- `tx_timer_create()`
- `tx_timer_info_get()`
- `tx_semaphore_put()` / `tx_semaphore_get()`
- `tx_time_get()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（默认 `1000`）
- 兼容 `TX_TIMER_PROCESS_IN_ISR`

## 硬件要求

无特殊外设要求，支持全部单核及双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-timer-periodic --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Timer/Periodic
cmake --build build/examples/tx-timer-periodic

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Timer/Periodic
cmake --build --preset dual-release
```

## 预期运行结果

- 定时器每 200 ms 触发一次，`delta` 稳定在 `200 ms` 左右，`reschedule` 为 `200`：
  `[00000400][I][TX_TMR_PER] count=2 delta=200 ms remaining=200 reschedule=200`
- `example_count` 每 200 ms 递增 1。

## 注意事项

- 首次到期时长由 `initial_ticks` 决定，后续重装周期由 `reschedule_ticks` 决定，二者可以相同也可按相位需求分别设置。
- 定时器回调中仅更新轻量计数并释放信号量，将日志输出延迟到监控线程执行。
