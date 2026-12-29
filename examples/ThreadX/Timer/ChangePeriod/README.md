<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 运行期修改定时器周期示例说明。 -->

# ThreadX 运行期修改定时器周期（`ThreadX/Timer/ChangePeriod`）

## 示例功能

演示在运行期动态调整软件定时器触发周期的规范顺序：先 `tx_timer_deactivate()` 停用，再 `tx_timer_change()` 写入新的初始与重装节拍，最后 `tx_timer_activate()` 重新激活。

示例依次在 `100 ms`、`250 ms`、`500 ms` 三个周期之间循环切换，每档采样两次到期实测间隔并核对 `tx_timer_info_get()` 的 `reschedule_ticks`。

## 主要 API

- `tx_timer_deactivate()`
- `tx_timer_change()`
- `tx_timer_activate()`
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
cmake -G Ninja -B build/examples/tx-timer-change --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Timer/ChangePeriod
cmake --build build/examples/tx-timer-change

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Timer/ChangePeriod
cmake --build --preset dual-release
```

## 预期运行结果

每次切换周期后都核对首次到期和重装间隔。起点为节拍 0 时仍计算无符号差值。首次采样和激活之间可能发生一次节拍中断，允许多计一拍，第二次间隔须等于目标节拍数。

- 日志依次打印三个目标周期对应的实测触发间隔：
  `[00000100][I][TX_TMR_CHG] target=100 ms sample=1 measured=100 ms fires=1`
  `[00000450][I][TX_TMR_CHG] target=250 ms sample=1 measured=250 ms fires=3`
  `[00001200][I][TX_TMR_CHG] target=500 ms sample=1 measured=500 ms fires=5`

## 注意事项

- **关键规范**：在 ThreadX 内核实现中，`tx_timer_change()` 仅在定时器未挂入激活链表时修改 `remaining_ticks` 和 `re_initialize_ticks`。若对运行中的定时器直接调用 `tx_timer_change()`，它仍返回 `TX_SUCCESS` 但更改会被忽略；务必严格执行 `deactivate -> change -> activate` 三步顺序。
