<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 单核定时器、信号量和队列示例。 -->

# 单核计数器

[app.c](app.c) 中的软件定时器每 100 ms 发送一次信号量。发送线程醒来后给序号加一，把结果写进队列。优先级更高的接收线程读取消息，更新 `example_count`，随后再次等待。2 KiB RAM 的芯片只建发送线程，直接更新计数，省掉队列和第二个线程。

启用 `-DWCH_USER_MODE=ON`（或使用 `single-user` 预设，默认关闭）时，CMake 自动切换到独立的 [user_app.c](user_app.c)：定时器与接收线程留在 M 态，发送线程在 U 态经静态授权表和 `ecall` 发送计数，U 代码位于 Flash XIP，U 数据与栈位于 SRAM `.bss (NOLOAD)`；各内核对 M/U 与 PMP 的硬件支持见 [M/U 与 PMP 速查](../../docs/user-mode.md)。

## 构建一块板

先按[根目录说明](../../README.md#先跑起来)准备工具。以下命令以 CH592X 为例。在 PowerShell 里修改第一行就能换到 `ch32v307rct6`、`ch583m`、`ch32v003f4p6` 等[已登记型号](../../manifests/targets.json)。

```powershell
$chip = "ch592x"
$out = "build/examples/$chip-release"
python tools/fetch.py --target $chip
cmake --preset single-release -B $out -DWCH_TARGET=$chip
cmake --build $out
python tools/check.py $out --target $chip
python tools/flash.py $out single --plan
python tools/mrs.py $out
```

目录内有 `single.elf`、`single.bin`、`device/` 和 `mrs3/`。只用 CMake 时可以跳过最后一行。这组命令不操作开发板。使用 `single-debug` 时也换一个输出目录。

## 怎么看运行结果

使用调试器时只需接好对应板子的调试口、供电和地线。先确认丝印、工作电压和[时钟要求](../../docs/single.md)。不需要串口模块，不用接 LED，程序不启用无线协议栈。

- `wch_fault` 正常为 0，`wch_timer_hz` 是启动时核对过的时钟频率。
- 放开运行 1 秒再暂停，`wch_ticks` 应约增加 1000，`example_count` 应约增加 10。调试器暂停的时间不能算在里面。
- 默认使用内核 SysTick 作为时基（`WCH_TIM=auto` / `systick`）；启用 SysTick 时禁止在任务或中断中调用原厂 SDK 的 SysTick 延时函数（`Delay_Init` / `Delay_Us` / `Delay_Ms`，CH569 含 `mDelayuS` / `mDelaymS`），任务延时请用 `tx_thread_sleep()`，或传 `-DWCH_TIM=<硬件定时器编号>` 切回硬件 TIM/TMR。
- 计数停了，先查 [启动和节拍排错](../../docs/single.md#运行不起来时先看哪儿)。
