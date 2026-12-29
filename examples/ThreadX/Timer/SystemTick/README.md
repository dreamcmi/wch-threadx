<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 系统 Tick 获取与时间基准示例说明。 -->

# ThreadX 系统 Tick 获取与时间基准（`ThreadX/Timer/SystemTick`）

## 示例功能

演示如何通过 `tx_time_get()` 获取 ThreadX 系统节拍计数，结合 `TX_TIMER_TICKS_PER_SECOND` 进行毫秒与节拍的双向换算，并与平台高精度硬件计数器（`example_platform_cycle_get()` / `example_platform_cycle_freq_hz()`）对比实际睡眠间隔。

## 主要 API

- `tx_time_get()`
- `tx_thread_sleep()`
- `example_ms_to_ticks()` / `example_ticks_to_ms()`
- `example_platform_cycle_get()` / `example_cycles_to_us()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`，即 1 Tick = 1 ms）

## 硬件要求

无特殊外设要求，支持全部单核及双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-timer-systick --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Timer/SystemTick
cmake --build build/examples/tx-timer-systick

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Timer/SystemTick
cmake --build --preset dual-release
```

## 预期运行结果

- 启动后首先打印系统节拍频率与高精度计数频率，随后每 500 ms 输出累计运行时间与两次采样间的真实 Tick 差与微秒差：
  `[00000500][I][TX_SYSTICK] round=1 tick=500 uptime=0.500 s delta=500 ticks (500000 us)`

## 注意事项

- 本仓库默认使用青稞内核 SysTick 作为 1 kHz RTOS 时基；**内核启动后严禁调用原厂 SDK 的 `Delay_Init()` / `Delay_Us()` / `Delay_Ms()`**，以免改写 SysTick 寄存器破坏节拍中断。
- `tx_time_get()` 返回 32 位无符号计数，在 1 kHz 节拍下约 49.7 天回绕一次；跨时间点比较请参见 `ThreadX/Timer/TickOverflow`。
