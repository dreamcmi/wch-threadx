<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief TraceX 多线程切换与调度序列分析示例说明。 -->

# TraceX 多线程切换与调度分析（`TraceX/Thread/SwitchTrace`）

## 示例功能

构造包含高优先级线程（`fast_t`）、同优先级协作让出（`peer_a` / `peer_b`）及定时休眠的 4 线程场景。用 `tx_trace_enable()` 和 `tx_trace_disable()` 抓取一段调度轨迹，用事件 `4126` 和 `4127` 标记本轮起止。

## 主要 API

- `tx_trace_enable()` / `tx_trace_disable()`
- `tx_trace_user_event_insert()`
- `tx_thread_relinquish()` / `tx_thread_sleep()`

## 依赖组件

- ThreadX（开启 `TX_ENABLE_EVENT_TRACE`）

## 必要配置宏

- `TX_ENABLE_EVENT_TRACE`（自动启用）

## 硬件要求

建议 RAM `>= 8 KiB` 的单核或双核目标。CH32H417 和 RAM 至少 32 KiB 的单核目标用 8 KiB 缓冲抓取 25 ms。更小的单核目标使用 2560 或 4096 B 缓冲，缩短窗口至 6 ms，窗口外每 1 ms 检查一次启动条件。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/trx-switch --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=TraceX/Thread/SwitchTrace
cmake --build build/examples/trx-switch

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=TraceX/Thread/SwitchTrace
cmake --build --preset dual-release
```

## 预期运行结果

- 每 1.2 秒捕获并统计一轮多线程切换事件：
  `[00000025][I][TRX_SW] round=1 runs(fast=4 a=5 b=5) ev(res=... susp=... slp=... rel=...)`
- 导出 `trace.trx` 并在 PC 端 TraceX 中打开，可清晰看到 `trx_ctrl`、`fast_t`、`peer_a`、`peer_b` 四条泳道上的切换箭头、休眠挂起与恢复序列。

## 注意事项

- 1 kHz 节拍每秒产生 2000 条中断进出记录。每轮冻结后检查当前轮号的首尾事件各有 1 条、三个工作线程都有进展，且存在恢复、挂起、休眠和主动让出记录。若起点已被覆盖，检查会失败。
