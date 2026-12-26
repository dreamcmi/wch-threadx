<!-- SPDX-License-Identifier: Apache-2.0
     @file tracex.md
     @brief 在青稞 ThreadX 工程中记录事件，导出本核 RAM 并用 TraceX 查看。 -->

# 用 TraceX 查看线程和中断

固件使用 ThreadX 自带的事件记录器，把最近的事件保存在本核 RAM。PC 端使用 [Eclipse ThreadX TraceX](https://github.com/eclipse-threadx/tracex)。不需要额外串口或下载脚本。

## 运行队列示例

按[快速上手](../README.md#先跑起来)准备环境，在仓库根目录选一组命令。

```powershell
# CH32V307VCT6，8 KiB 缓冲区
python tools/fetch.py --target ch32v307vct6
cmake --preset single-trace
cmake --build --preset single-trace

# CH32H417QEU6，每个运行核各 96 KiB
python tools/fetch.py
cmake --preset dual-trace
cmake --build --preset dual-trace
```

用[原厂工具](../tools/README.md#用原厂工具烧录)写入对应 BIN，调试时加载同一次构建、同一运行核的 ELF。需要 MRS3 工程时，运行 `python tools/mrs.py build/examples/single-trace` 或 `python tools/mrs.py build/examples/dual-trace`。用 IDE 重新编译后改用 IDE 生成的 ELF。

修改追踪参数后，先确认 CMake 配置成功再导出。若配置失败，缓存可能已更新，编译清单却仍是上一次的。两者的追踪开关、时钟或容量不一致时，导出器会在写入工程前报错。修正选项并重新配置后再试。

| 运行方式 | 构建目录中的 BIN | 导出时加载的 ELF |
| --- | --- | --- |
| V307 | `single.bin` | `single.elf` |
| H417 V3F | `v3f.bin` | `v3f.elf` |
| H417 V5F | `v5f_pair.bin` | `v5f.elf`，引导核没有缓冲区 |
| H417 AMP | `amp_pair.bin` | 分别用 `amp_v3f.elf`、`amp_v5f.elf` 导出两个文件 |

[单核示例](../examples/single/queue.c)每 100 ms 发一次消息，[H4 示例](../examples/dual/queue.c)每秒一次。先运行一到两个发送周期，再暂停。在 TraceX 中找到 `sender` 和 `receiver`，观察接收线程等待队列、发送线程唤醒接收线程、接收线程取走消息后再次阻塞的过程。也能看到经过 `WCH_THREADX_IRQ` 的中断进入和退出。

## 导出 .trx

暂停目标核，尽量停在线程或空闲循环里，避免在记录器写到一半时抓取。连接该核的 GDB 已加载对应 ELF 后，执行以下命令。输出路径相对于 GDB 当前工作目录，可用 `pwd` 查看。AMP 请给两个文件取不同的名字。

```gdb
p/x &wch_trace_buffer[0]
p sizeof(wch_trace_buffer)
dump binary memory threadx.trx &wch_trace_buffer[0] (&wch_trace_buffer+1)
```

也可以在调试器的内存窗口按前两条命令给出的首地址和字节数保存为原始二进制。保留完整的头部、对象表和事件区，不要手动重排环形缓冲区。用 TraceX 的 **File → Open** 打开文件。

若文件打不开，先核对 ELF 和当前核。缓冲区首个 32 位字应为 `0x54585442`，文件长度应等于 `sizeof(wch_trace_buffer)`。找不到该符号时，检查是否开启了追踪、是否误选了 `v5f_boot.elf`，以及是否在内核初始化完成后暂停。

## 给已有工程开启追踪

配置时附加 `-DWCH_TRACE=ON`，无需改示例入口。内核高层初始化结束后、调用 `tx_application_define()` 前，端口已调用一次 `tx_trace_enable()`。不要重复启用。关闭时改为 `-DWCH_TRACE=OFF` 并重新构建。

| CMake 选项 | 普通预设默认值 | 用途 |
| --- | --- | --- |
| `WCH_TRACE` | `OFF` | 同时启用内核、端口和应用的事件追踪 |
| `WCH_TRACE_BYTES` | `8192` | 每核分配的总字节数，填 4 的倍数，使用十进制 |
| `WCH_TRACE_OBJECTS` | `16` | 对象表项数，给线程、队列、定时器等留足位置，包含启用的系统定时器线程 |
| `WCH_TRACE_CLOCK` | `timer` | 复用节拍计数器。改为 `sequence` 时按事件递增，只反映先后顺序 |

对象表按每个运行核单独计算。`basic` 和 `amp` 默认各需 2 项，`timer`、`queue` 和 M/U 示例各需 4 项。使用 `TX_TIMER_PROCESS_IN_ISR` 时没有系统定时器线程，分别减 1 项。[V307 和 V317 的 NetX Duo 示例](../cmake/single/README.md)需 13 项，建议将 `WCH_TRACE_BYTES` 调为 1536 以适配 32 KiB RAM。低于内置示例的估算值时 CMake 会给出警告，仍可构建。表满后事件继续写入，新增对象的名字可能缺失。自定义应用请按同时存在的对象峰值预留。

当前 RV32 布局的头部占 48 字节，每个对象占 48 字节，每条事件占 32 字节。8 KiB、16 个对象能容纳 230 条事件。1 kHz 节拍每秒至少写入 2000 条中断进出事件，最多约保留 115 ms，其他事件会缩短时间窗口。缓冲区写满会覆盖最旧的记录。扩容前查看链接报告，给线程栈和应用数据留出余量。

## 时间戳与限制

`timer` 使用当前计数器的原始单位，不另外占用定时器。按无符号 32 位差值计算时间间隔，再除以对应频率。两次采样之间不能跨过一整圈计数范围。

| 节拍源 | 每秒计数 |
| --- | --- |
| H4 SysTick0 / SysTick1 | `HCLKClock` |
| 单核 SysTick | `wch_timer_hz`，CH32V103 为 `wch_timer_hz / 8` |
| TIM | 1,000,000 |
| CH5xx TMR | `wch_timer_hz` |

使用自动重装计数器时，ThreadX 初始化期间持续关中断，计数器可能已多次重装。此阶段的时间戳统一为 0，保留事件顺序。首次调度后若已有节拍挂起，时间戳暂记在第一拍边界，等节拍交付后再计入拍内时间。请勿用这段记录测量启动耗时或首个中断的时长。CH32V103 的连续计数 SysTick 和 `sequence` 模式不受此处理影响。

正常运行时，自动重装计数器把已处理的整拍、待处理的一拍和拍内计数相加。长时间关中断导致多拍积压时无法从一个到期标志还原全部时间。调试暂停、改变时钟和记录本身也会影响时序。AMP 两核的时间原点独立。使用 SysTick 时，内核启动后禁止调用原厂 SDK 的 `Delay_Init`、`Delay_Us`、`Delay_Ms` 等 SysTick 延时函数。
