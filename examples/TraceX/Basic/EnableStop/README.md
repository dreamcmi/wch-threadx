<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief TraceX 追踪缓冲区初始化、启用与停止示例说明。 -->

# TraceX 缓冲区初始化、启用与停止（`TraceX/Basic/EnableStop`）

## 示例功能

演示 MCU 端 **ThreadX Event Trace**（`TX_ENABLE_EVENT_TRACE`）最基础的生命周期控制流程：

1. 应用显式声明 4 字节对齐的静态缓冲区 `g_trace_buffer`。
2. 调用 `tx_trace_enable()` 初始化 `.trx` 头部（魔数 `0x54585442` / `TXTB`）、登记所有已创建内核对象并开始记录事件；验证重复启用返回 `TX_NOT_DONE`。
3. 连续执行 6 轮信号量释放、获取和休眠一拍。冻结后逐项检查每类记录都有 6 条并且缓冲区未写满。
4. 调用 `tx_trace_disable()` 冻结缓冲区，验证重复停止返回 `TX_NOT_DONE`，并通过 FNV-1a 校验和确认停止后不再写入新事件，可安全导出 `.trx` 供 PC 端 TraceX GUI 分析。

## 主要 API

- `tx_trace_enable()`
- `tx_trace_disable()`
- `tracex_example_inspect()` / `tracex_example_log_summary()`

## 依赖组件

- ThreadX（开启 `TX_ENABLE_EVENT_TRACE`，由 `cmake/threadx.cmake` 自动启用）

## 必要配置宏

- `TX_ENABLE_EVENT_TRACE`（`WCH_EXAMPLE=TraceX/*` 时自动定义，且不启用端口层自动初始化 `WCH_TRACE_BYTES`，由示例自主控制启停）

## 硬件要求

建议 RAM `>= 8 KiB` 的单核或双核目标。默认使用 4096 B 缓冲。RAM 不超过 16 KiB 时使用 1536 或 2048 B，调用 `tx_trace_event_filter(TX_TRACE_INTERNAL_EVENTS)` 滤除节拍和调度内部记录，保留信号量与休眠 API 记录。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/trx-enable --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=TraceX/Basic/EnableStop
cmake --build build/examples/trx-enable

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=TraceX/Basic/EnableStop
cmake --build --preset dual-release
```

## 预期运行结果

- 每轮输出冻结校验结果、捕获事件数及对应的 GDB 内存导出命令：
  ```text
  [00000056][I][TRX_EN] round=1 frozen_verified=YES sem_puts=6
  [00000056][I][TRX_EN] trx magic=0x54585442 base=0x2000... size=4096 B fnv1a=0x...
  [00000056][I][TRX_EN] GDB: dump binary memory trace.trx 0x2000... 0x2000...
  ```
- 按打印的 GDB 命令导出 `trace.trx` 后，在 PC 端 Eclipse ThreadX TraceX 中通过 **File → Open** 即可查看图形化时间轴。

## 注意事项

- **区分两层工具**：`tx_trace_*` 是运行在 MCU 内的 ThreadX 事件记录器；TraceX 是运行在 PC 上用于离线可视化分析 `.trx` 文件的图形工具。
- 导出 `.trx` 前调用 `tx_trace_disable()` 或暂停芯片，可避免读取到写到一半的环形记录。
