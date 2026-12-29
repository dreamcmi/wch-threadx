<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 单线程创建示例说明。 -->

# ThreadX 单线程创建（`ThreadX/Thread/SingleThread`）

## 示例功能

演示 Eclipse ThreadX 最基础的线程创建流程：使用静态分配的 `TX_THREAD` 控制块和 16 字节对齐栈空间创建一个工作线程，并在线程内周期休眠、更新全局计数 `example_count` 与输出日志。

## 主要 API

- `tx_thread_create()`
- `tx_thread_sleep()`
- `tx_time_get()`

## 依赖组件

- ThreadX

## 必要配置宏

- `TX_TIMER_TICKS_PER_SECOND`（本仓默认 `1000`）
- `TX_ENABLE_STACK_CHECKING`（可选，本仓默认开启用于栈检查）

## 硬件要求

无特殊外设要求，支持全部单核（含 2 KiB RAM 目标）及双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/tx-single --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=ThreadX/Thread/SingleThread
cmake --build build/examples/tx-single

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=ThreadX/Thread/SingleThread
cmake --build --preset dual-release
```

## 预期运行结果

- 线程每 500 ms 唤醒一次，日志输出递增的 `cycle` 与当前系统 `tick`：
  `[00000500][I][TX_HEARTBEAT] cycle=1 tick=500`
- 在无串口单核目标上，可在调试器中观察 `example_count` 每 500 ms 加 1。

## 注意事项

- 线程栈须满足 `TX_MINIMUM_STACK` 且按 16 字节对齐（使用 `EXAMPLE_STACK_ALIGN`）。
- 本例使用 `TX_AUTO_START`，内核启动调度后线程立即进入就绪队列。
