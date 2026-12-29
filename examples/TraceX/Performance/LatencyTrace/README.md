<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief TraceX 周期抖动、唤醒延迟与区间性能分析示例说明。 -->

# TraceX 延迟与抖动性能剖析（`TraceX/Performance/LatencyTrace`）

## 示例功能

将 ThreadX Event Trace 自定义区间打点与平台高精度硬件计数器（`example_platform_cycle_get()`）相结合，在单次冻结快照中同步完成三项典型实时性能剖析：

1. **周期任务唤醒抖动**：采样 5 ms 周期休眠的真实耗时与理想周期偏差（`USER_EVT_JITTER_SAMPLE = 4166`）。
2. **信号量跨线程唤醒延迟**：记录低优先级调用 `tx_semaphore_put()` 到高优先级线程 `lat_hi` 恢复执行的周期数（min/avg/max）与微秒耗时（`USER_EVT_WAKE_LATENCY = 4167`）。
3. **自定义算法区间剖析**：在算法首尾插入 `USER_EVT_WORK_BEGIN`（`4168`）和 `USER_EVT_WORK_END`（`4169`），便于与 PC 端 TraceX 的时间标尺（Time Delta）及执行画像（Execution Profile）交叉核对。

## 主要 API

- `tx_trace_enable()` / `tx_trace_disable()`
- `tx_trace_event_filter()`（小容量目标）
- `tx_trace_user_event_insert()`
- `tx_semaphore_put()` / `tx_semaphore_get()`
- `example_platform_cycle_get()` / `example_cycles_to_us()`

## 依赖组件

- ThreadX（开启 `TX_ENABLE_EVENT_TRACE`）

## 必要配置宏

- `TX_ENABLE_EVENT_TRACE`（自动启用）

## 硬件要求

CH32H417 和 RAM ≥ 32 KiB 的单核目标为本例单独分配 8 KiB 追踪缓冲。20 ms 采样窗口内，节拍中断、线程切换和信号量事件会占用大量记录槽，4 KiB 环形缓冲可能覆盖最早的抖动打点。

RAM < 32 KiB 的单核目标沿用[公共缓冲容量](../../common/tracex_example_common.h)。每次启用追踪后，示例过滤内核内部事件和信号量 API 事件，保留全部用户打点。此时快照缺少完整调度轨迹，不能据此分析线程 CPU 占比。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/trx-latency --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=TraceX/Performance/LatencyTrace
cmake --build build/examples/trx-latency

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=TraceX/Performance/LatencyTrace
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮冻结快照后分别核对 4 次抖动、8 次唤醒、1 次区间开始和 1 次区间结束。全部 14 个打点齐全后输出统计，休眠 1.5 秒再开始下一轮。
  ```text
  [00000025][I][TRX_LAT] round=1 jitter_max=... us wake(min/avg/max=.../.../... cyc, max=... us)
  [00000025][I][TRX_LAT] round=1 work=... cyc (... us) marks=14
  ```
- 使用默认 `WCH_TRACE_CLOCK=timer` 时，按[计数器频率](../../../../docs/tracex.md)设置 PC 端 TraceX GUI，可在图形时间轴上测量 `4168 -> 4169` 的时间差。保留完整调度轨迹的目标还可查看 **View → Execution Profile**。选择 `sequence` 后事件仅表示先后顺序。

## 注意事项

- 开启 `TX_ENABLE_EVENT_TRACE` 本身会在每次内核 API 与中断路径上引入少量事件写入开销；评估最终量产极限延迟时，请以关闭 `TX_ENABLE_EVENT_TRACE` 的基线固件（如 `ThreadX/Performance/ContextSwitchBench`）实测为准。
