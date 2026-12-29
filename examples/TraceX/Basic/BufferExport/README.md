<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief TraceX 追踪缓冲区头部解析与 .trx 导出示例说明。 -->

# TraceX 缓冲区头部解析与导出（`TraceX/Basic/BufferExport`）

## 示例功能

演示如何将 MCU 片内 RAM 中的 ThreadX Event Trace 环形缓冲区完整、一致地导出为标准 `.trx` 文件并在 PC 端 TraceX GUI 中打开分析：

1. 将追踪缓冲区声明为固定全局符号 `g_export_trace_buffer`，便于 GDB / OpenOCD / MRS3 直接定位。
2. 采集一轮队列/信号量交互后调用 `tx_trace_disable()` 冻结快照。
3. 解析 `TX_TRACE_HEADER`（魔数 `0x54585442`、对象表范围、环形事件起止与当前指针）并列出对象注册表中全部线程与内核对象。
4. 打印 FNV-1a 校验和、GDB/OpenOCD 一键导出命令，以及串口十六进制转储帧（默认预览前 128 B；编译时定义 `-DTRACEX_EXPORT_FULL_UART=1` 可通过串口输出完整 `.trx` 数据）。

## 主要 API

- `tx_trace_enable()` / `tx_trace_disable()`
- `tracex_example_inspect()` / `tracex_example_log_objects()` / `tracex_example_dump_hex()`

## 依赖组件

- ThreadX（开启 `TX_ENABLE_EVENT_TRACE`）

## 必要配置宏

- `TX_ENABLE_EVENT_TRACE`（自动启用）
- `TRACEX_EXPORT_FULL_UART`（可选，`0` 为 128 B 预览，`1` 为全量串口十六进制输出）

## 硬件要求

建议 RAM `>= 8 KiB` 的单核或双核目标。

## 初始化及运行方法

```powershell
# 单核 CH32V307RC
cmake -G Ninja -B build/examples/trx-export --toolchain cmake/wch.cmake -DCMAKE_BUILD_TYPE=Release -DWCH_TARGET=ch32v307rct6 -DWCH_EXAMPLE=TraceX/Basic/BufferExport
cmake --build build/examples/trx-export

# 双核 CH32H417QEU6
cmake --preset dual-release -DWCH_EXAMPLE=TraceX/Basic/BufferExport
cmake --build --preset dual-release
```

## 导出 `.trx` 并在 PC 端 TraceX 打开

### 方式一：WCH-Link + GDB（推荐）

在看到日志输出 `=== .trx snapshot #1 ready ===` 后暂停目标核，执行日志中打印的命令：

```gdb
dump binary memory trace.trx &g_export_trace_buffer[0] (&g_export_trace_buffer+1)
```

### 方式二：OpenOCD

```text
dump_image trace.trx <base_addr> <size_bytes>
```

### 方式三：无调试器时经串口还原

开启 `TRACEX_EXPORT_FULL_UART=1`，截取日志中 `TRX_HEX_BEGIN` 至 `TRX_HEX_END` 之间的十六进制行保存为 `trx.txt`，用 Python 一行转为二进制文件：

```powershell
python -c "import re,pathlib; bs=bytes(int(x,16) for l in pathlib.Path('trx.txt').read_text().splitlines() if ': ' in l for x in l.split(': ',1)[1].split()); pathlib.Path('trace.trx').write_bytes(bs); print(len(bs))"
```

最后打开 PC 端 **Eclipse ThreadX TraceX** → **File → Open** 选择 `trace.trx` 即可（**不要**手动重排环形缓冲区）。

## 注意事项

- 必须先调用 `tx_trace_disable()` 或通过调试器暂停 CPU 后再导出内存，避免读到半条写入中的事件。
- 若 PC 端 TraceX 提示无法打开，请首先确认文件头前 4 字节小端序为 `42 54 58 54`（即 32 位字 `0x54585442` = `TXTB`）且文件大小等于缓冲区总字节数。
