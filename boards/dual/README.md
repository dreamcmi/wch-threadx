<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32H417QEU6 官方板的启动顺序、串口归属、USB 接线和故障现场说明。 -->

# H4 双核板级启动（`boards/dual/`）

[boot.c](boot.c) 是 V3F 和 V5F 共同的 `main()` 入口，[ethernet.c](ethernet.c) 在启用 `WCH_NETX` 时提供 CH32H417QEU6 片内 10/100M PHY 复位、链路协商与 PF0/PF2（AF10）状态灯驱动（基于 `wch_ticks` 计时，不调用 SDK `Delay_*`）。默认板为 CH32H417QEU6 官方开发板，另外四个封装也走同一份引导，串口设置见下文。

## 其他 H4 型号怎么用

CH32H415REU6、CH32H416RDU6、CH32H417MEU6、CH32H417WEU6 共用这里的引导和 [CH32H417EVT-1.81](../../manifests/versions.cmake)，都按 25 MHz 外部晶振配置。CH32H416RDU6 的程序空间按 480 KiB 计，另外三款按 960 KiB 计。示例只用前 192 KiB，V3F 在前 64 KiB，V5F 从 `0x00010000` 开始，最多 128 KiB。四个目标都设置 `WCH_H4_NO_UART`，不假定 PA2 已引出。调试器里看 `wch_last_event` 指向的事件名和 `wch_last_value`，各核分别查看。

```powershell
python tools/fetch.py --target ch32h416rdu6
cmake --preset dual-release -B build/examples/h416-release -DWCH_TARGET=ch32h416rdu6
cmake --build build/examples/h416-release
```

构建时自动生成双核 AMP 镜像 `build/examples/h416-release/amp_pair.bin`。写入前核对芯片型号和程序区布局，操作见[原厂工具烧录](../../tools/README.md#用原厂工具烧录)。

这些型号只做离线检查。下文串口接线和上板记录适用于 QEU6 官方板。

## 上电之后 `boot.c` 的执行顺序

1. 关闭全局中断和硬件压栈。进门先执行 `csrci mstatus, 8` 和 `csrw 0x804, zero`，关掉原厂启动代码开启的青稞硬件自动压栈和中断嵌套，改由 ThreadX 端口的软件栈帧接管。
2. V3F 完成全局硬件初始化。只有 V3F 镜像执行 `SystemInit()`（配成 V5F 400 MHz、V3F 100 MHz、HCLK 100 MHz）和 `route_timers()`（一次性打开两核所需的 TIM 时钟，并用 `NVIC_SetAllocateIRQ()` 分配定时器中断归属，避免双核同时改写 RCC）。QEU6 官方板在这一步同时打开 GPIOA、AFIO 和 USART2 时钟。使用硬件以太网的 [NetX 示例](../../examples/NetX/README.md)在 V3F 上定义 `WCH_H4_ETH`，通过 `route_eth()` 启动 ETH PLL、使能 ETH 与 GPIOF 时钟，并按运行模式把 `ETH_IRQn` 分配给 V3F（单核 V3F）或 V5F（V5F 单核与双核 AMP）。CH32H417QEU6 的 TLS 和独立 Crypto 示例还会在 V3F 启动阶段完成[硬件随机数源](../../soc/ch32h4/netx_random.c)初始化。
3. 两核各自调 `SystemAndCoreClockUpdate()` 更新 `HCLKClock`。QEU6 官方板通过 `WCH_CONSOLE_OWNER` 决定哪个核初始化 USART2 并在 PA2（AF7）发送，PA3 留给应用。V3F 单核和 AMP 模式由 V3F 输出，AMP 下 V5F 的 `wch_log()` 为空操作。V5F 单核模式由 V5F 输出。
4. 按运行模式唤醒 V5F 并启动内核：V3F 单核（`Run_Core == 0`）直接调 `tx_kernel_enter()`；V5F 单核（`Run_Core == 1`）由 V3F 打 `fence iorw, iorw` 屏障后调 `NVIC_WakeUp_V5F(0x00010000)` 唤醒 V5F，随后 V3F 留在 `wfi` 循环中，V5F 启动后进入 `tx_kernel_enter()`；AMP 双核（`Run_Core == 2`）由 V3F 先调 `amp_init()` 初始化共享 RAM（`0x2017F000`）和 IPC，打屏障后唤醒 V5F，两核再各自调 `tx_kernel_enter()`。

## 片内 Flash 存储分区

[storage.c](storage.c) 和 [storage.h](storage.h) 为 CH32H417QEU6 的 V5F 单核纯 M 态示例选择分区。只有显式选用 `-DWCH_LEVELX_MEDIA=INTERNAL` 时才启用。V3F 完成引导后休眠，两个镜像都受链接断言限制。程序使用前 192 KiB，分区地址按 [CH32H417EVT-1.81 的容量检测](../../soc/ch32h4/README.md#片内-flash-适配)选择。

| 容量 | 物理擦除页 | [NorFlash](../../examples/FileX/Storage/NorFlash/README.md) 和 [NorFileSystem](../../examples/LevelX/FileX/NorFileSystem/README.md) 共用第 104～111 页 | [DriverAdapter](../../examples/LevelX/NOR/DriverAdapter/README.md) 独占第 112～119 页 |
| --- | --- | --- | --- |
| 480 KiB | 4 KiB | `0x08068000`～`0x0806FFFF` | `0x08070000`～`0x08077FFF` |
| 960 KiB | 8 KiB | `0x080D0000`～`0x080DFFFF` | `0x080E0000`～`0x080EFFFF` |

只使用空白专用区或本例已建立的卷。960 KiB 模式下每页的高 4 KiB 也必须留空，回收时会擦除整页。示例输出的 `bytes=32768` 指映射给 LevelX 的容量。

### 复位与重新烧录

- **验证复位持久性**时，等示例输出 `PASS`，直接按复位键或重新上电，观察计数是否连续。此步骤不重新下载固件。
- **首次烧录、换固件或重新下载前**，用原厂工具确认容量，备份上表两个完整物理分区并校验备份。禁用整片擦除，核对实际擦除范围。即使镜像与分区地址互不重叠，烧录异常也可能使分区数据丢失。
- **烧录失败、超时或调试器断线后**，不要自动重试。重连后先停核，保留原备份，另存并校验当前分区，再决定如何恢复或重新下载。若卷标消失、数据不一致或无法稳定读回，先停止写入。空白分区会触发首次建卷，直接运行示例可能改写现场。
- **验证跨下载保留**时，下载后先停核，核对两个分区与下载前的备份，确认一致后再启动。仅凭复位后计数递增或卷标存在，无法确认跨下载保留了全部文件。

## 串口接线

使用 `dual-debug`、`dual-release` 或 `dual-user` 时，将 PA2 接到 WCH-Link 或 USB 转串口模块的 RX 引脚，两端共地，串口配置为 115200 8N1。

## P1 全速 USB 设备口

CH32H417QEU6-R0 的 V3F 单核 [USBX 示例](../../docs/usbx.md)使用 P1 的 PA11（DM）和 PA12（DP）。PB3、PB4 分别接 CC1、CC2，运行时须留给 P1。移到其他板型前先核对 Type-C 接线和已有的下拉电阻。

[usbfs.c](usbfs.c) 的 `wch_usbfs_clock_init()` 在线程中启用两个 CC 引脚的受电端下拉（Rd），等待 240 ms 让主机识别连接。示例不协商 USB PD，也不控制 VBUS。USBFS 时钟取自 480 MHz USBHS PLL 十分频，USBHS 和 USBSS 控制器均不启动。[设备驱动](../../ports/usbx/usbfs/README.md)准备好 EP0 后才开放 USBFS 中断和 D+ 上拉。

## P2 高速 USB 设备口

CH32H417QEU6-R0 的 P2 使用 USBHS。**P2 的 D+（PB8）和 D−（PB9）与 P3 的 SWCLK 和 SWDIO 共用引脚。** 烧录前拔掉 P2。测试时断开 WCH-LinkE，再用支持 USB 2.0 高速数据的线把 P2 接到电脑。换板时先核对供电接线，避免并联两个电源。

V3F 在 `boot.c` 的 `route_usbhs()` 中把 USBHS 和 TIM6 的中断一起分配给运行 USBX 的核，支持 V3F 单核和 V3F 引导的 V5F 单核。引导阶段保留调试口。示例启动后等待 5 秒，随后由应用核调用 [usbhs.c](usbhs.c) 的 `wch_usbhs_clock_init()`。板载 25 MHz HSE 为 USBHS PLL 提供参考时钟，PLL 锁定后才关闭双线调试并开启 UTMI 和 USBHS 时钟。P2 的超高速通道未启用。

如需重新连接调试器，先断开 P2，接回 WCH-LinkE，复位后在示例的 5 秒等待窗口内连接并暂停。包间隔计时和向量绑定见[芯片层说明](../../soc/ch32h4/README.md)。

## 故障现场（`wch_fault`）

纯 M 态的 `HardFault_Handler` 和 `NMI_Handler` 共用 [fault.S](../../soc/ch32h4/fault.S) 入口，包含 V5F 单核运行时的 V3F 引导镜像。入口先保存三个 CSR，重建本核的 `gp` 和启动栈指针，再调用 [boot.c](boot.c) 的 `wch_h4_fault()`。即使原栈指针损坏，也能记录故障。此时 `wch_fault_caller` 和 `wch_fault_detail` 均为 0。M/U 运行核的异常仍由[端口汇编](../../ports/threadx/qingke/i/context.S)处理。

软件停机时，`wch_panic()` 和 `wch_panic_detail()` 在 `wch_fault_caller` 保存调用方返回地址，后者另在 `wch_fault_detail` 保存附加值。两条停机路径都在关中断状态下记录现场，写完故障码后调用一次弱符号钩子 `wch_panic_hook()`。钩子返回后原地停核。

用 GDB 或 OpenOCD 读取 `wch_fault` 可看到 4 个 32 位字段：

- `wch_fault.code`：统一故障码（定义见 [wch_fault.h](../../ports/threadx/qingke/wch_fault.h)）
- `wch_fault.pc`：当时的 `mepc`
- `wch_fault.cause`：当时的 `mcause`
- `wch_fault.status`：纯 M 态硬件异常记录入口清除 MIE 前的 `mstatus`，软件停机记录关中断后的值

常见故障码包括 `0x10`（节拍定时器分频不合法）、`0x11`（串口发送超时）、`0x20`（应用层 ThreadX API 失败，真实 `status` 在 `wch_fault_detail`，调用点在 `wch_fault_caller`）、`0xA1`（AMP 对端 5 秒无进展）、`0xE0`（`tx_kernel_enter` 意外返回）、`0xE1`（中断系统栈溢出）和 `0xF0`（HardFault 或 NMI，查看 `wch_fault.cause` 区分）。其他故障码见 [ThreadX 排错速查](../../docs/threadx.md#6-双核-h417-和排错速查)。
