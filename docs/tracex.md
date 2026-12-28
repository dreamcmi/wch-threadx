<!-- SPDX-License-Identifier: Apache-2.0
     @file tracex.md
     @brief TraceX 事件追踪在 WCH 青稞平台上的适配情况、效果与移植方法。 -->

# TraceX 事件追踪

## 适配情况

TraceX 不需要接串口，也不用另加通信协议。固件直接打开 ThreadX 自带的事件记录器，把线程切换、挂起恢复、队列/信号量/定时器操作，以及经过 `WCH_THREADX_IRQ` 的中断进出事件写进本核 RAM 的环形数组 `wch_trace_buffer`。排查问题时暂停芯片，把这块内存原样导出成 `.trx` 文件，用 PC 端的 [Eclipse ThreadX TraceX](https://github.com/eclipse-threadx/tracex) 打开就能看时间轴。

青稞端口通过 [tx_port.h](../ports/threadx/qingke/tx_port.h) 的 `TX_PORT_SPECIFIC_POST_INITIALIZATION` 钩子，在内核高层初始化完成、`tx_application_define()` 之前自动调一次 `wch_trace_init()`（即 `tx_trace_enable()`），应用入口不用改代码。凡是走 `WCH_THREADX_IRQ` 的节拍和外设中断，进出 ISR 都会自动记入缓冲区。

时间戳支持两种模式。默认的 `timer` 模式直接读当前节拍计数器，不另占硬件定时器，靠 [trace_clock.h](../soc/trace_clock.h) 把已处理的整拍数、挂起拍和拍内计数拼成 32 位值（V103 单独读连续运行的 SysTick）。算时间间隔时取无符号 32 位差值再除以频率：H4 SysTick 为 `HCLKClock`，单核 SysTick 为 `wch_timer_hz`（V103 除以 8），TIM 为 `1,000,000`，CH5xx TMR 为 `wch_timer_hz`。改用 `sequence` 模式则不读计数器，每条事件序号加 1，只看先后顺序。

单核芯片、H417 双核（各运行核缓冲区独立）、[FileX RAM 盘](filex.md)、NetX Duo 示例和单口 USBX 示例都能开启追踪。双口 USBX 做了两套栈的符号隔离，32 KiB RAM 也已见底，暂不支持。

RV32 布局下文件头占 48 B，每个对象表项占 48 B，每条事件占 32 B。按默认的 8 KiB、16 个对象算，留给事件区的 7,376 B 能存 230 条记录。1 kHz 节拍光中断进出每秒就要记 2,000 条，8 KiB 最多只保留最近约 115 ms，写满后循环覆盖最老的记录。对象表满后事件继续写，只是新增对象的名字会缺失。

## 适配效果

离线验证跑通了 13 组配置、31 个 BIN 的构建与镜像核对，并用 RV32 仿真覆盖了 `CH32V307`、`CH32H417`（V3F / V5F / AMP）、`CH32V006`、`CH32V103`、`CH585M` 和 `CH32V003`，包含自动重装边界、首拍挂起、连续计数和序号模式。导出的 `.trx` 样本全部通过官方 TraceX 原生 TML 解析库核对。关闭 `WCH_TRACE` 时，生成的固件和接入追踪前逐字节一致。

实板方面，已在 `CH32V317WCU6` 的 NetX Duo 固件（TIM6 + 硬浮点，1536 B / 13 项，32 KiB RAM 链接后余 48 B；早一版 12 项余 80 B）上跑通网络流量并抓取缓冲区，头魔数、环形指针和事件结构都正常。

纯内核队列预设（`single-trace`、`dual-trace`）还没在实板上核对真实中断号、时间戳精度和记录开销，也还没把实板文件直接放进 Windows TraceX GUI 界面打开。另外，自动重装计数器在内核初始化期间一直关着中断，这段时间的事件时间戳统一记为 0（只保留顺序）；首次开中断时若已有节拍挂起，时间戳暂定在第一拍边界。因此不能用启动开头那几条事件测开机耗时或首个中断时长；正常运行时若长时间关中断导致一次积压多拍，单个到期标志也还原不出全部跨拍时间。

## 如何移植代码到自己的项目中

### 1. 先在本仓库跑一遍预设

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

仓库里其他预设也可以直接追加 `-DWCH_TRACE=ON`，并按需调整三个参数：

| CMake 选项 | 默认值 | 说明 |
| --- | --- | --- |
| `WCH_TRACE` | `OFF` | 打开或关闭 TraceX |
| `WCH_TRACE_BYTES` | `8192` | 每核缓冲总字节数（4 的倍数，十进制） |
| `WCH_TRACE_OBJECTS` | `16`，FileX 示例为 `6` | 每核对象表项数（包含系统定时器线程） |
| `WCH_TRACE_CLOCK` | `timer` | `timer` 复用节拍计数器，`sequence` 按序号递增 |

`basic` / `amp` 至少需 2 项，`timer` / `queue` / M-U 需 4 项（开启 `TX_TIMER_PROCESS_IN_ISR` 的小容量型号减 1 项）。NetX Duo 需 13 项（32 KiB RAM 建议把 `WCH_TRACE_BYTES` 设为 `1536`）。

V317 USBX 单口 WinUSB 至少需 11 项、CDC ACM 需 16 项（32 KiB RAM 可用 `WCH_TRACE_BYTES=4096`、`WCH_TRACE_OBJECTS=32`）。H417 的 [P1 全速](usbx.md#h417-p1-全速设备)和 [P2 高速](usbx.md#h417-p2-高速设备)均多用一个信号量等待设备配置，WinUSB 至少需 12 项、CDC ACM 需 17 项。开启追踪后整包也走 ThreadX 统一中断入口。

[FileX RAM 盘](filex.md#怎么看读写结果)固定用 6 项，分别登记系统定时器线程、应用线程、FileX 定时器、介质互斥锁、介质和文件。

需要 MRS3 工程时，先确认 CMake 配置成功再运行 `python tools/mrs.py <构建目录>`，缓存和编译清单不一致时导出器会直接报错。

### 2. 搬进你自己的工程

如果工程已经接好本仓库的青稞 ThreadX 端口，接入 TraceX 分三步：

1. 给 ThreadX 内核、青稞端口和应用统一加上宏：`TX_ENABLE_EVENT_TRACE`、`WCH_TRACE_BYTES=8192`（4 字节对齐，至少装下 `48 + 48 * 对象数 + 64` 字节）、`WCH_TRACE_OBJECTS=16`（按同时存在的线程、队列、信号量、互斥锁、定时器峰值留余量）。用硬件时间戳再加 `WCH_TRACE_TIMER`，不加就走 `sequence` 序号模式。
2. 开启 `WCH_TRACE_TIMER` 时，把 `soc/trace_clock.h` 拷进工程，在节拍驱动 `tick.c` 里定义 `WCH_TRACE_HZ`、`WCH_TRACE_PENDING`、`WCH_TRACE_COUNT` 后 `#include "trace_clock.h"`（参考 `soc/single/tick.c` 或 `soc/dual/tick.c`），提供 `ULONG wch_trace_timestamp(void)`。自己实现也行，但函数里不能改写计数器，也不能清中断标志。
3. 不要在应用里重复调用 `tx_trace_enable()`。`ports/threadx/qingke/dispatch.c` 里的 `wch_trace_init()` 会在 `tx_application_define()` 之前自动调一次。如果想在应用层自己管缓冲区和启停，去掉 `WCH_TRACE_BYTES` 宏，改在 `tx_application_define()` 里手动分配数组并调用 `tx_trace_enable()`。

### 3. 导出 `.trx` 文件与排错

让板子跑过一两个业务周期后暂停目标核（尽量停在线程或 idle 循环里，避开写记录写到一半的状态）。在加载了同一次构建、同一运行核 ELF 的 GDB 中执行：

```gdb
p/x &wch_trace_buffer[0]
p sizeof(wch_trace_buffer)
dump binary memory threadx.trx &wch_trace_buffer[0] (&wch_trace_buffer+1)
```

用 MRS3 或其他调试器的内存导出窗口，按前两条命令给的首地址和字节数保存为原始二进制文件效果一样。不要手动重排环形缓冲区，直接用 PC 端 TraceX 的 **File → Open** 打开。

排查导出失败先查三件事：

- 双核 AMP 两核的缓冲和时间原点各自独立，要分别加载 `amp_v3f.elf` 和 `amp_v5f.elf` 导成两个 `.trx` 文件；V5F 单核加载 `v5f.elf`，不要错选没有缓冲区的 `v5f_boot.elf`。
- TraceX 打不开文件时，先看文件头 4 字节（小端 32 位字应为 `0x54585442`，即 `TXTB`），再核对文件大小是否等于 `sizeof(wch_trace_buffer)`。对不上通常是暂停得太早（内核还没初始化完），或者加载的 ELF 和板载固件不是同一回编的。
- 使用 SysTick 做节拍和时间戳时，内核启动后不要调用原厂 `Delay_Us` / `Delay_Ms`。
