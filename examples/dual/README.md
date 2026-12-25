<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32H417 两线程计数器示例的代码流程、串口输出与修改指南。 -->

# H4 双核计数器示例（`examples/dual/`）

本目录只有一个源文件 [app.c](app.c)，演示 CH32H417 上标准 ThreadX 应用的基本结构。板级 `main()` 在 [boot.c](../../boards/dual/boot.c) 中配好时钟、串口和节拍，最后调用 `tx_kernel_enter()`，ThreadX 初始化完成后会进入 `tx_application_define()`。

## 示例结构

示例包含两个线程、一个软件定时器、一个信号量和一个队列，所有线程栈均 16 字节对齐。

1. 周期软件定时器 `timer`（回调 `on_timer`）：每 10 ms 触发一次（`1000 / 100 = 10 ticks`），回调只向信号量 `pulse` 释放一次计数，不做打印或阻塞。
2. 计数线程 `producer`（函数 `count_samples`，优先级 10，栈 2 KiB）：循环等待信号量 `pulse`，收到后将本地 `count` 加一并写入容量为 4 个 `ULONG` 的队列 `messages`。
3. 打印线程 `consumer`（函数 `print_count`，优先级 5，栈 2 KiB）：循环等待队列 `messages`。由于优先级（5）高于计数线程（10），消息入队后会立刻抢占运行；每收满 100 条（1 秒）调一次 `wch_log("count", count / 100)` 从串口输出当前秒数。

在双核 AMP 模式下，V3F 和 V5F 各自运行一套独立实例（各有自己的 `timer`、`pulse`、`messages` 和线程）。`print_count` 每次收到 10 ms 消息时顺带调用 `amp_poll()` 推进核间握手（不要改成每秒才调一次，否则容易触发 5 秒对端超时 `0xA1`）。串口只由 V3F 输出，V5F 的 `wch_log` 为空操作，因此每秒输出两行：`count` 为 V3F 秒计数，`peer` 为 V3F 确认的 V5F 握手序号。

## 运行与串口输出

按[根目录快速上手](../../README.md#先跑起来)编译、检查并烧录后，接好 USART2（PA2 接串口模块 RX，115200 8N1）。输出第一列是核编号（`3` 为 V3F，`5` 为 V5F），中间是事件名，末尾是 8 位十六进制数：

```text
3 CH32H417EVT-1.81 ThreadX-v6.5.2.202603b_rel 05F5E100
3 tick SysTick 00000000
3 count 00000001
3 count 00000002
3 count 00000003
```

第一行末尾 `05F5E100` 为 100,000,000（HCLK 100 MHz）；第二行表示当前使用 `SysTick0`（切回硬件 TIM 时输出 `tick TIM 00000006`）。AMP 模式下，每行 `count` 后会紧跟一行 `3 peer XXXXXXXX`。默认使用 SysTick 时，请勿在应用代码中调用原厂 `Delay_Init` / `Delay_Us` / `Delay_Ms`，任务内延时请改用 `tx_thread_sleep()`。

## 把计数线程切到 U 态

在仓库根目录执行下面四行（前三行只构建和校验，最后一行会把双核示例写入开发板）：

```powershell
cmake --preset dual-user
cmake --build --preset dual-user
python tools/check.py build/examples/dual-user
python tools/flash.py build/examples/dual-user amp --flash
```

该预设同时打开 `WCH_USER_MODE` 和 `WCH_PMP`，默认的 `dual-release` 不开这两个宏。结合 [app.c](app.c) 中的 `grants` 和 `count_samples`，执行过程如下：

1. M 态定时器每 10 ms 释放一次 `pulse`。
2. U 态计数线程通过 `wch_u_semaphore_get(WAIT_PULSE, TX_WAIT_FOREVER)` 等信号，信号未到时由 ThreadX 调度其他线程。
3. 拿到信号后，线程在用户栈上递增 `count`，再调用 `wch_u_queue_send` 发送；它只能对授权表里的两个对象执行对应操作。
4. 优先级更高的 M 态打印线程收到消息后抢占计数线程，串口输出和 AMP 握手仍全部由它完成。

收齐第一秒的 100 条消息后，串口先输出 `M/U PMP 00000001`，随后 `count` 每秒加一。只开 `WCH_USER_MODE` 时标志为 `00000000`，没有硬件内存隔离。若整秒未收到消息，打印线程输出 `counter stopped` 和最近一次用户故障码，并继续推进 AMP 握手；可在调试器里查看 `wch_user_fault`。

示例为计数线程分配了两块 2 KiB 栈：原来的 `producer_stack` 给 ThreadX 和系统调用用，新增的 `user_stack` 给业务函数用。用户函数用 `WCH_USER_CODE` 标记，不能直接调用串口驱动或普通 `tx_*` 函数，其余限制见[混合态说明](../../docs/user-mode.md)。

## 改成自己的应用

- 默认 M 态示例里，`count_samples` 可以直接读外设；混合态下由 M 态驱动采集数据，再通过队列交给 U 态线程处理。
- 接入外设中断时，不要在 `app.c` 里直接写 `__attribute__((interrupt))` 函数，应按[移植说明](../../docs/porting.md#2-给自己的应用接入外设中断)用 `WCH_THREADX_IRQ` 把向量绑到普通 C 回调，在回调里以 `TX_NO_WAIT` 发送消息唤醒线程。
- 双核应用如果沿用现有 `amp.c` 通道，需保证两核线程都能高频调用 `amp_poll()`；如果不需要这个心跳通道，可以把两核 `app.c` 里的 `amp_poll()` 和 `peer` 打印一并删掉，换成自己的共享内存或 IPC 协议。

## 离线验证

没有开发板时，可先按[快速上手](../../README.md#先跑起来)生成固件，再从仓库根目录核对镜像内容和双核布局。

```powershell
python tools/check.py build/examples/dual-release --check-only
```
