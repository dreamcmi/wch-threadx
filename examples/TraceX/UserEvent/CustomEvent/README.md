<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief TraceX 自定义用户事件插入示例说明。 -->

# TraceX 自定义用户事件（`TraceX/UserEvent/CustomEvent`）

## 示例功能

演示如何在业务代码关键节点插入自定义追踪事件（User Event），把应用状态机、传感器采样值、告警编号和耗时参数直接融合到 ThreadX 内核时间轴中：

1. 基于官方保留范围 `TX_TRACE_USER_EVENT_START`（`4096`）至 `TX_TRACE_USER_EVENT_END`（`65535`）定义 4 个业务事件 ID（`FRAME_BEGIN`、`ADC_SAMPLE`、`ALARM_TRIP`、`FRAME_END`）。
2. 调用 `tx_trace_user_event_insert(id, i1, i2, i3, i4)` 写入 4 个 32 位业务载荷字段。
3. 每轮先演示使用 `TX_TRACE_USER_EVENTS` 屏蔽用户事件，确认过滤后未写入用户记录。重新启用缓冲区后，在同一轮采集中设置再解除过滤，录制完整业务帧。
4. 冻结后验证本帧有 1 条开始、4 条采样、2 条告警和 1 条结束，回读 `FRAME_END` 的 4 个信息字段。日志与导出文件使用同一份冻结数据。

## 主要 API

- `tx_trace_user_event_insert()`
- `tx_trace_event_filter(TX_TRACE_USER_EVENTS)` / `tx_trace_event_unfilter(TX_TRACE_USER_EVENTS)`
- 常量：`TX_TRACE_USER_EVENT_START`（4096）、`TX_TRACE_USER_EVENT_END`（65535）

## 依赖组件

- ThreadX（开启 `TX_ENABLE_EVENT_TRACE`）

## 必要配置宏

- `TX_ENABLE_EVENT_TRACE`（自动启用）

## 硬件要求

建议 RAM `>= 8 KiB` 的单核或双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/trx-uevt --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=TraceX/UserEvent/CustomEvent
cmake --build build/examples/trx-uevt

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=TraceX/UserEvent/CustomEvent
cmake --build --preset dual-release
```

## 预期运行结果

- 每 1.2 秒输出一帧自定义事件写入、载荷校验及过滤对照结果：
  `[00000005][I][TRX_UEVT] frame=1 user_ev=8 filtered=0 end_info=(1,2550,2,42 us)`
- 在 PC 端 TraceX GUI 中打开导出的 `.trx`，可通过 **File → Custom Events** 将 `4096..4099` 映射为可读缩写图标（如 `FB`、`SA`、`AL`、`FE`），点击图标即可查看 4 个 `Info Field` 载荷。

## 注意事项

- 事件 ID `0..4095` 保留给 ThreadX/FileX/NetX/USBX 官方组件使用，切勿将自定义事件落入该范围，以免被 PC 端 TraceX 误解析为内核系统事件。
- `tx_trace_user_event_insert()` 内部自带短临界区，既可在线程中调用，也可在 ISR 或定时器回调中安全调用。
