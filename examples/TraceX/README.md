<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief TraceX 事件追踪组件示例总索引与 PC 端分析工具使用指南。 -->

# TraceX 事件追踪示例总览

本目录包含面向 **Eclipse ThreadX Event Trace / TraceX** 的 10 个独立教学与诊断示例及公共辅助模块 [common/](common/tracex_example_common.h)。

## 重要概念区分：MCU 事件记录器 vs PC 端 TraceX GUI

使用 TraceX 前必须分清以下两个协同工作的组成部分：

| 层次 | 所在位置 | 职责与接口 |
| --- | --- | --- |
| **ThreadX Event Trace（事件记录器）** | MCU 固件内 | 编译时开启 `TX_ENABLE_EVENT_TRACE`，运行期通过 `tx_trace_enable()`、`tx_trace_disable()`、`tx_trace_event_filter()`、`tx_trace_user_event_insert()` 等 API 将线程切换、中断进出、同步原语和用户事件写入片内 RAM 环形缓冲区 |
| **Eclipse ThreadX TraceX（GUI 分析工具）** | PC 端（Windows） | 离线打开从 MCU 内存导出的原始 `.trx` 二进制文件，可视化展示多线程时间轴、中断抢占、优先级反转、执行占比与事件间隔 |

本仓库端口级适配详情、时间戳模式（`timer` / `sequence`）和实板记录见[TraceX 适配文档](../../docs/tracex.md)。

## 实板验证范围

[2026-12-29 的 H417 复测](../README.md#实板验证范围)在 CH32H417QEU6 的 V3F 上运行了全部 10 个示例，均达到 MCU 端短测要求。使用默认 `timer` 时间戳和示例自有缓冲区，检查了追踪启停、满缓冲通知、事件过滤、软中断和线程事件。[LatencyTrace](Performance/LatencyTrace/README.md) 在该板上用 8 KiB 缓冲区保留了完整的 14 个标记。小容量目标的缓冲区和过滤策略不同，需另行验证。

[BufferExport](Basic/BufferExport/README.md) 初测时曾完整导出 4096 字节。调整时间戳后的复测仅核对了默认 128 字节预览的末 96 字节和结束标记。该版本的完整导出、全量串口还原和 PC 端 TraceX GUI 打开文件仍待验证。

## `TraceX/*` 示例与 `-DWCH_TRACE=ON` 的区别

- `single-trace` 选择 [EnableStop](Basic/EnableStop/README.md)（CH32V307VCT6），`dual-trace` 选择 [BufferExport](Basic/BufferExport/README.md)（CH32H417QEU6）。两个预设都沿用默认的 `WCH_TRACE=OFF`。选择任一 TraceX 示例时，CMake 自动定义 `TX_ENABLE_EVENT_TRACE`，由示例调用 `tx_trace_enable()` 和 `tx_trace_disable()` 管理自有缓冲区。
- 给其他应用附加 `-DWCH_TRACE=ON` 时，青稞端口在 `tx_application_define()` 之前启用 `wch_trace_buffer`，大小由 `WCH_TRACE_BYTES` 指定。若给 TraceX 示例也加此选项，示例收到 `TX_NOT_DONE` 后会停用端口记录器，再切换到自有缓冲区。构建时需为两份缓冲区预留 RAM。

## 公共辅助模块

所有追踪示例均按 `WCH_TRACE_CLOCK` 选择时间戳。默认 `timer` 使用本核节拍计数器，导入 GUI 后按[时基频率](../../docs/tracex.md)设置换算。显式指定 `-DWCH_TRACE_CLOCK=sequence` 只记录事件先后，不能由事件间隔推算耗时或 CPU 占比。示例通过平台计数器单独测得的微秒值不受此选项影响。

| 文件 | 职责 |
| --- | --- |
| [common/tracex_example_common.h](common/tracex_example_common.h) | 缓冲区容量/栈大小适配、`tracex_example_stats_t` 结构与辅助接口声明 |
| [common/tracex_example_common.c](common/tracex_example_common.c) | `TX_TRACE_HEADER` 解析、对象注册表枚举、按事件 ID/区间统计、FNV-1a 校验和、GDB/OpenOCD 命令提示与串口十六进制导出 |

## 示例索引（共 10 个）

| 分类 | 示例路径 | 核心演示内容与关键 API |
| --- | --- | --- |
| Basic | [TraceX/Basic/EnableStop](Basic/EnableStop/README.md) | 静态缓冲区初始化、`tx_trace_enable()` 启用与 `tx_trace_disable()` 冻结校验 |
| Basic | [TraceX/Basic/BufferFullNotify](Basic/BufferFullNotify/README.md) | `tx_trace_buffer_full_notify()` 写满回绕通知与“满即冻结”单次抓取模式 |
| Basic | [TraceX/Basic/EventFilter](Basic/EventFilter/README.md) | `tx_trace_event_filter()` / `tx_trace_event_unfilter()` 按类别过滤与恢复事件 |
| Basic | [TraceX/Basic/BufferExport](Basic/BufferExport/README.md) | 解析 `.trx` 头部与对象注册表，提供 GDB/OpenOCD/MRS3/串口导出全流程 |
| Thread | [TraceX/Thread/SwitchTrace](Thread/SwitchTrace/README.md) | 多线程高优先级抢占、同优先级让出与休眠切换序列抓取分析 |
| Thread | [TraceX/Thread/PriorityInversionTrace](Thread/PriorityInversionTrace/README.md) | 在同一份快照中对比 `TX_NO_INHERIT` 优先级反转与 `TX_INHERIT` 优先级继承 |
| Thread | [TraceX/Thread/SyncPrimitivesTrace](Thread/SyncPrimitivesTrace/README.md) | 信号量、互斥量与消息队列多原语协同事件追踪 |
| Interrupt | [TraceX/Interrupt/IsrTrace](Interrupt/IsrTrace/README.md) | 真实 PFIC 软中断 `tx_trace_isr_enter_insert()` / `exit_insert()` 与唤醒轨迹 |
| UserEvent | [TraceX/UserEvent/CustomEvent](UserEvent/CustomEvent/README.md) | `tx_trace_user_event_insert()`（`4096..65535`）自定义业务打点与载荷回读 |
| Performance | [TraceX/Performance/LatencyTrace](Performance/LatencyTrace/README.md) | 周期任务抖动、信号量唤醒延迟与自定义区间性能剖析 |

## 如何导出 `.trx` 并在 PC 端 TraceX 打开

1. **构建并运行任一 TraceX 示例**：

   ```powershell
   # 单核 CH32V307RC
   cmake -G Ninja -B build/examples/trx-demo --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=TraceX/Basic/BufferExport
   cmake --build build/examples/trx-demo

   # 双核 CH32H417QEU6
   cmake --preset dual-release -DWCH_EXAMPLE=TraceX/Basic/BufferExport
   cmake --build --preset dual-release
   ```

2. **导出内存中的原始 `.trx` 缓冲区**（示例会在冻结缓冲区后打印准确基址与字节数）：
   - **WCH-Link + GDB**：连接调试器暂停目标核后执行日志中的命令：
     ```gdb
     dump binary memory trace.trx 0x2000xxxx 0x2000yyyy
     ```
   - **OpenOCD**：
     ```text
     dump_image trace.trx 0x2000xxxx 4096
     ```
   - **MounRiver Studio 3**：在 Memory 导出窗口输入首地址和长度保存为原始二进制文件 `.trx`。
   - **串口十六进制导出**：在 `TraceX/Basic/BufferExport` 中定义 `TRACEX_EXPORT_FULL_UART=1`，按其 README 提供的 Python 一行脚本将十六进制帧还原为 `trace.trx`。
3. **PC 端 TraceX GUI 分析**：
   - 下载并打开 [Eclipse ThreadX TraceX](https://github.com/eclipse-threadx/tracex)。
   - 选择 **File → Open** 直接加载 `trace.trx`（**切勿**手工重排环形缓冲，TraceX 会按头部 `current_pointer` 自动还原时间序）。
   - 若加载失败，先核对前 4 字节小端魔数是否为 `0x54585442`（ASCII `BTXT` / 字面 `TXTB`）且文件大小与缓冲区字节数一致。
   - 双核 CH32H417 AMP 模式下，V3F 与 V5F 各自维护独立的追踪缓冲区与时间戳原点，须分别加载 `amp_v3f.elf` 与 `amp_v5f.elf` 导出为两个独立的 `.trx` 文件。
