<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief TraceX 追踪缓冲区满回调通知示例说明。 -->

# TraceX 缓冲区满回调通知（`TraceX/Basic/BufferFullNotify`）

## 示例功能

演示如何通过 `tx_trace_buffer_full_notify()` 注册环形缓冲区写满回绕回调，实现“计数回绕”与“写满自动冻结（One-Shot Capture）”两种常见抓取模式：

1. 注册回调 `on_trace_buffer_full(VOID *buffer)` 并启用 2048 B 追踪缓冲区。
2. 循环调用 `tx_trace_user_event_insert()` 快速填满事件区，前两次写满允许环形覆写并累加 `g_full_callbacks`。
3. 第 3 次写满时在回调内调用 `tx_trace_disable()` 冻结缓冲区，验证传入的 `buffer` 指针与缓冲区首地址完全一致且记录完整停在最新窗口。

## 主要 API

- `tx_trace_buffer_full_notify()`
- `tx_trace_enable()` / `tx_trace_disable()`
- `tx_trace_user_event_insert()`

## 依赖组件

- ThreadX（开启 `TX_ENABLE_EVENT_TRACE`）

## 必要配置宏

- `TX_ENABLE_EVENT_TRACE`（自动启用）

## 硬件要求

建议 RAM `>= 8 KiB` 的单核或双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/trx-full --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=TraceX/Basic/BufferFullNotify
cmake --build build/examples/trx-full

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=TraceX/Basic/BufferFullNotify
cmake --build --preset dual-release
```

## 预期运行结果

- 每秒完成一轮 3 次写满回绕并自动冻结：
  ```text
  [00000005][I][TRX_FULL] round=1 wraps=3 inserted=147 cb_buf=0x2000... frozen=YES
  [00000005][I][TRX_FULL] trx objs=2/8 events=49/49 cursor=0 timer_mask=0xFFFFFFFF
  ```

## 注意事项

- `tx_trace_buffer_full_notify()` 注册的回调函数在内核插入事件的**关中断临界区**（甚至中断服务程序内部）触发，严禁在回调中阻塞、申请内存或执行串口打印。
- 若希望实现“无损连续流式追踪”，可在满回调中把满缓冲地址投递给后台导出线程并立即切换至另一块空闲缓冲（乒乓双缓冲策略）。
