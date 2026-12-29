<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 上下文切换基准测试示例说明。 -->

# ThreadX 上下文切换基准测试（`ThreadX/Performance/ContextSwitchBench`）

## 示例功能

通过两个优先级相邻的线程（`pong` 高于 `ping`）配合两个二值信号量，每 1 秒连续执行 200 轮（400 次）乒乓上下文切换，借助 `example_platform_cycle_get()` 与 `example_platform_cycle_freq_hz()` 测量并输出单次切换的平均、最小、最大硬件周期数及微秒耗时。

## 主要 API

- `tx_semaphore_put()` / `tx_semaphore_get()`
- `example_platform_cycle_get()` / `example_platform_cycle_freq_hz()`

## 依赖组件

- ThreadX

## 必要配置宏

- `WCH_FAST_SWITCH`（默认 `ON`，可对比关闭前后的主动切换开销）
- `WCH_INLINE_IRQ`（默认 `ON`）

## 硬件要求

无特殊外设要求，支持全部单核及双核目标。使用默认 SysTick 时基时计数分辨率达到 CPU/HCLK 周期级；若切换为 1 MHz 基础定时器（TIM），分辨率为 1 us。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC（Release 模式获得真实优化后性能）
cmake -G Ninja -B build/examples/tx-perf-csw --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Performance/ContextSwitchBench
cmake --build build/examples/tx-perf-csw

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Performance/ContextSwitchBench
cmake --build --preset dual-release
```

## 预期运行结果

- 每 1 秒输出一次 400 次切换的统计摘要：
  `[00001000][I][TX_CSW] batch=1 avg=240 cyc/sw (1.666 us) min=218 max=612 cyc/sw`
  （不同芯片主频、编译选项与节拍源下数值不同，`max` 可能包含偶发系统节拍中断时间。）

## 注意事项

- 测量值包含一次 `tx_semaphore_put()` + 一次 `tx_semaphore_get()` + 一次线程切换的完整往返均摊开销。
- 对比优化前后性能时，请确保板型、主频、编译优化等级（`Release`）和 ABI 一致，并在真机上采样；仿真器时间不能代表真实芯片硬件延迟。
