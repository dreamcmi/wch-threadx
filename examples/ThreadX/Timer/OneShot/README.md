<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 单次软件定时器示例说明。 -->

# ThreadX 单次软件定时器（`ThreadX/Timer/OneShot`）

## 示例功能

演示如何创建 `reschedule_ticks = 0` 的单次软件定时器，并在到期回调中通过信号量通知工作线程：

1. 首轮以 `TX_AUTO_ACTIVATE` 自动启动，创建前记录节拍，后续轮次在重新激活前记录。到期回调保存终点，启动日志耗时不会缩短首轮读数。期望为 300 ms，采样与激活之间若刚好发生节拍中断，允许多计一拍。
2. 到期后通过 `tx_timer_info_get()` 验证定时器已自动停用（`active == TX_FALSE`）且不再重复触发。
3. 验证直接对已到期的单次定时器调用 `tx_timer_activate()` 会返回 `TX_ACTIVATE_ERROR`，演示先 `tx_timer_change()` 重装初始节拍再 `tx_timer_activate()` 的正确重用流程。

## 主要 API

- `tx_timer_create()`
- `tx_timer_info_get()`
- `tx_timer_change()`
- `tx_timer_activate()`
- `tx_semaphore_put()` / `tx_semaphore_get()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（默认 `1000`）
- 兼容 `TX_TIMER_PROCESS_IN_ISR`（小容量芯片默认开启，回调内不阻塞）

## 硬件要求

无特殊外设要求，支持全部单核及双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-timer-oneshot --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Timer/OneShot
cmake --build build/examples/tx-timer-oneshot

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Timer/OneShot
cmake --build --preset dual-release
```

## 预期运行结果

- 约每 700 ms 完成一轮（300 ms 单次定时 + 400 ms 静默观察），日志输出类似：
  `[00000300][I][TX_TMR_ONE] round=1 timer=oneshot_tmr fires=1 elapsed=300 ms active=0`
- 观察 `example_count` 随轮次单调递增。

## 注意事项

- 单次定时器到期后内部 `remaining_ticks` 为 0，再次激活前必须先调用 `tx_timer_change()` 装填新的 `initial_ticks`。
- 当目标开启 `TX_TIMER_PROCESS_IN_ISR` 时，定时器回调运行在系统节拍中断上下文中，严禁调用任何可能阻塞的 API。
