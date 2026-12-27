<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief H4 双核分场景极简示例说明、串口输出与 M/U 切换方法。 -->

# H4 双核示例（`examples/dual/`）

板级 `main()` 在 [boot.c](../../boards/dual/boot.c) 中配好时钟和串口后调用 `tx_kernel_enter()`。内核初始化节拍并进入示例的 `tx_application_define()`，每核先[注册线程栈错误通知](../README.md#共用的错误检查)，再创建应用对象。

| `-DWCH_EXAMPLE=` | 对应源文件 | 说明 |
| --- | --- | --- |
| `auto`（默认） | 纯 M：`v3f`/`v5f` 用 [basic.c](basic.c)，`amp_v3f`/`amp_v5f` 用 [amp.c](amp.c)<br>M/U：`v3f`/`v5f` 用 [user_mode.c](user_mode.c)，`amp_v3f`/`amp_v5f` 用 [user_amp.c](user_amp.c) | 一次构建即可同时跑单核与双核 AMP 最小示例 |
| `basic` | [basic.c](basic.c) | 单个线程每秒 `tx_thread_sleep` 一次并打印 `count` |
| `timer` | [timer.c](timer.c) | 周期软件定时器（1 s）发信号量唤醒工作线程并打印 `count` |
| `queue` | [queue.c](queue.c) | 发送线程每秒入队，高优先级接收线程取出并打印 `count` |
| `amp` | `amp_v3f`/`amp_v5f` 用 [amp.c](amp.c)（`v3f`/`v5f` 用 [basic.c](basic.c)） | 两核每 10 ms 调用 `amp_poll()` 推进 IPC/HSEM 握手，每秒打印 `count` 与 `peer` |
| `user_mode` | `v3f`/`v5f` 用 [user_mode.c](user_mode.c)，`amp_v3f`/`amp_v5f` 用 [user_amp.c](user_amp.c) | U 态线程经 `ecall` 发送队列消息，M 态线程接收、打印并在 AMP 中推进握手（需 `-DWCH_USER_MODE=ON`） |
| `netx` | `v3f`/`v5f`/`amp_v5f` 用 [netx.c](netx.c)（复用 [netx_echo.h](../netx_echo.h)），`amp_v3f` 用 [amp.c](amp.c) | 片内 10/100M PHY、IPv4 Ping、UDP 5007 与 TCP 5007 回显，AMP 下同步推进双核心跳（仅 `ch32h417qeu6` 纯 M 态） |

## 构建与串口输出

默认构建（`WCH_EXAMPLE=auto`）按[根目录快速上手](../../README.md#先跑起来)执行即可；切换独立示例时传 `-DWCH_EXAMPLE=timer` 或 `-DWCH_EXAMPLE=queue`（建议放进独立构建目录）：

```powershell
cmake --preset dual-release -B build/examples/dual-queue -DWCH_EXAMPLE=queue
cmake --build build/examples/dual-queue
```

构建时会自动生成[组合镜像](../../docs/threadx.md#6-双核-h417-和排错速查)。V3F 单核用 `v3f.bin`，V5F 单核用 `v5f_pair.bin`，双核 AMP 用 `amp_pair.bin`。三种镜像都从程序区偏移 `0` 写入，写完回读比对，详见[原厂工具烧录](../../tools/README.md#用原厂工具烧录)。

烧录后接好 USART2（PA2 接串口模块 RX，115200 8N1）。输出第一列为核编号（`3` 为 V3F，`5` 为 V5F），中间为事件名，末尾为 8 位十六进制数：

```text
3 CH32H417EVT-1.81 ThreadX-v6.5.2.202603b_rel 05F5E100
3 tick SysTick 00000000
3 count 00000001
3 count 00000002
3 count 00000003
```

第一行末尾 `05F5E100` 为 100,000,000（HCLK 100 MHz）；第二行表示当前使用 `SysTick0`（切回硬件 TIM 时输出 `tick TIM 00000006`）。运行 `amp` 模式且启用 [amp.c](amp.c) / [user_amp.c](user_amp.c) 时，V3F 每秒会紧跟一行 `3 peer XXXXXXXX` 表示已确认的 V5F 握手序号（串口只由 V3F 输出，V5F 的 `wch_log` 为空操作）。默认使用 SysTick 时，请勿在应用代码中调用原厂 `Delay_Init` / `Delay_Us` / `Delay_Ms`，任务内延时请使用 `tx_thread_sleep()`。

## 体验 M/U 混合态与 PMP

在仓库根目录构建混合态示例。运行双核 AMP 时，选用 `build/examples/dual-user/amp_pair.bin`。

```powershell
cmake --preset dual-user
cmake --build --preset dual-user
```

该预设同时开启 `WCH_USER_MODE` 与 `WCH_PMP`（`dual-release` 默认关闭）：

- 单核镜像（`v3f` / `v5f`）编译 [user_mode.c](user_mode.c)：U 态线程 `count_samples` 每秒调用 `wch_u_sleep` 和 `wch_u_queue_send` 向队列发送计数，M 态线程 `print_count` 取出并从串口打印。
- 双核 AMP 镜像（`amp_v3f` / `amp_v5f`）编译 [user_amp.c](user_amp.c)。U 态线程每 10 ms 上报序号，M 态线程每次收消息推进一次 `amp_poll()`，每满 100 条输出 `count` 和 `peer`。
- 两种示例的 U 态线程都只持有 `SEND_COUNT`（下标 0）一个句柄。用户函数标记为 `WCH_USER_CODE`，`user_stack` 和 `producer_stack` 分别为 2 KiB 的 U 栈和内核栈。开启 PMP 后，U 态不能直接访问串口、AMP 或内核对象。同核 U 线程共享的代码区和数据区大小见 [M/U 与 PMP 指南](../../docs/user-mode.md#底层原理与-pmp-布局要点)。

### 计数停止时的 AMP 握手

`user_amp.c` 的 M 线程每次最多等队列 1 秒。若返回 `TX_QUEUE_EMPTY`，它仍调用 `amp_poll()`，再记录 `counter stopped` 和本核最近的 `wch_user_fault.cause`。因此单侧 U 线程退出或异常终止后，M 线程仍可回应对核。若对核确实停止应答，超过 5 秒仍会报 `0xA1`。

官方板 AMP 模式只有 V3F 发送串口日志。V5F 计数停止时，用调试器查看 V5F 的 `producer` 和 `wch_user_fault`。单核运行的 `user_mode.c` 一直等待队列，计数停止时也需用调试器检查。具体见[出错先查哪里](../../docs/user-mode.md#出错先查哪里)。

## NetX Duo 直连回显

驱动设计、实测速率和移植步骤见 [docs/netxduo.md](../../docs/netxduo.md)。

在 `CH32H417QEU6` 开发板上使用片内 10/100M PHY，从板载 RJ45 口直连电脑有线网卡（自动协商）。示例固定地址为 `169.254.41.7/16`（出厂 MAC 无效时回退本地地址 `02:57:43:48:04:17`），默认沿用 SysTick0/SysTick1 与 `wfi` 空闲（无需 `TX_NO_WFI`）：

```powershell
python tools/fetch.py --target ch32h417qeu6 --netx
cmake --preset dual-netx
cmake --build --preset dual-netx
```

需要 MRS3 工程时执行 `python tools/mrs.py build/examples/dual-netx`。构建目录会生成三类可从偏移 `0` 烧录的镜像：

- `v3f.bin`：V3F（100 MHz）单独运行 ThreadX 与 NetX Duo 回显。
- `v5f_pair.bin`：V3F 引导镜像配置时钟、ETH PLL 与中断路由并唤醒 V5F，由 V5F（400 MHz）运行 ThreadX 与 NetX Duo 回显。
- `amp_pair.bin`：V3F 运行 [amp.c](amp.c) 维持双核心跳并负责 USART2 串口日志，V5F 运行 [netx.c](netx.c) 同时处理 NetX Duo 回显与 `amp_poll()` 握手。

烧录回读并复位后，待电脑有线网卡获取 `169.254.x.x/16` 地址，可按[单核回显命令](../single/README.md#netx-duo-直连回显)执行 `ping -4 169.254.41.7` 并测试 **UDP 5007** 与 **TCP 5007** 回显。PF0/PF2（AF10）输出 PHY 状态灯，持有串口的核在链路变化时输出 `eth link`；调试器中 `example_count` 计 UDP 回显包数，`tcp_echo_bytes` 计 TCP 回显字节数。

## 改成自己的应用

- 接入外设中断时，不要直接写 `__attribute__((interrupt))` 函数，请按 [ThreadX 移植文档](../../docs/threadx.md#5-接节拍和自己的外设中断)用 `WCH_THREADX_IRQ` 把向量绑到普通 C 回调，在回调里以 `TX_NO_WAIT` 唤醒线程。
- 双核应用若沿用 `amp.c` 心跳通道，请保持高频调用 `amp_poll()`（避免触发 5 秒对端超时 `0xA1`）；不需要该通道时可直接以 [basic.c](basic.c) / [queue.c](queue.c) 为起点，替换成自己的 IPC 或共享内存协议。
