<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 定时器动态启停示例说明。 -->

# ThreadX 定时器动态启停（`ThreadX/Timer/StartStop`）

## 示例功能

演示如何在运行期按需启动和停止软件定时器：

1. 使用 `TX_NO_ACTIVATE` 创建初始停用状态的周期定时器（100 ms）。
2. 调用 `tx_timer_activate()` 启动定时器，同时验证重复激活返回 `TX_ACTIVATE_ERROR`。
3. 运行 350 ms 后调用 `tx_timer_deactivate()` 停用定时器，并通过 `tx_timer_info_get()` 读取停用时保留的剩余节拍。
4. 在停用期休眠 300 ms，断言触发计数完全冻结，随后循环进入下一轮启停。

## 主要 API

- `tx_timer_create()`（`TX_NO_ACTIVATE`）
- `tx_timer_activate()`
- `tx_timer_deactivate()`
- `tx_timer_info_get()`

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
cmake -G Ninja -B build/examples/tx-timer-startstop --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Timer/StartStop
cmake --build build/examples/tx-timer-startstop

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Timer/StartStop
cmake --build --preset dual-release
```

## 预期运行结果

- 每 650 ms 输出一轮运行与停用校验结果：
  `[00000650][I][TX_TMR_CTL] cycle=1 active_fires=3 total=3 stopped_rem=50 ticks`
- `example_count` 每轮递增 1。

## 注意事项

- `tx_timer_deactivate()` 会把停用瞬间剩余的节拍数保存在控制块内；直接再次 `tx_timer_activate()` 将从剩余节拍继续倒计时，若需从完整周期重新开始，请先调用 `tx_timer_change()`。
- 对已停用的定时器重复调用 `tx_timer_deactivate()` 是安全幂等的，直接返回 `TX_SUCCESS`。
