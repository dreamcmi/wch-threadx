<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief CH32H417QEU6 官方板的启动顺序、串口归属和故障现场说明。 -->

# H4 双核板级启动（`boards/dual/`）

[boot.c](boot.c) 是 V3F 和 V5F 共同的 `main()` 入口。默认板为 CH32H417QEU6 官方开发板，另外四个封装也走同一份引导，串口设置见下文。

## 其他 H4 型号怎么用

CH32H415REU6、CH32H416RDU6、CH32H417MEU6、CH32H417WEU6 共用这里的引导和 [CH32H417EVT-1.81](../../manifests/versions.cmake)，都按 25 MHz 外部晶振配置。CH32H416RDU6 的程序空间按 480 KiB 计，另外三款按 960 KiB 计。示例只用前 192 KiB，V3F 在前 64 KiB，V5F 从 `0x00010000` 开始，最多 128 KiB。四个目标都设置 `WCH_H4_NO_UART`，不假定 PA2 已引出。调试器里看 `wch_last_event` 指向的事件名和 `wch_last_value`，各核分别查看。

```powershell
python tools/fetch.py --target ch32h416rdu6
cmake --preset dual-release -B build/examples/h416-release -DWCH_TARGET=ch32h416rdu6
cmake --build build/examples/h416-release
python tools/check.py build/examples/h416-release --target ch32h416rdu6
python tools/flash.py build/examples/h416-release amp --plan
```

这些型号只做离线检查。下文串口接线和上板记录适用于 QEU6 官方板。

## 上电之后 `boot.c` 的执行顺序

1. 关闭全局中断和硬件压栈。进门先执行 `csrci mstatus, 8` 和 `csrw 0x804, zero`，关掉原厂启动代码开启的青稞硬件自动压栈和中断嵌套，改由 ThreadX 端口的软件栈帧接管。
2. V3F 完成全局硬件初始化。只有 V3F 镜像执行 `SystemInit()`（配成 V5F 400 MHz、V3F 100 MHz、HCLK 100 MHz）和 `route_timers()`（一次性打开两核所需的 TIM 时钟，并用 `NVIC_SetAllocateIRQ()` 分配定时器中断归属，避免双核同时改写 RCC）。示例和测量模式使用的 GPIOA、AFIO、USART2 时钟也在这一步打开。
3. 两核各自调 `SystemAndCoreClockUpdate()` 更新 `HCLKClock`。示例模式下通过宏 `WCH_CONSOLE_OWNER` 决定串口归属并初始化 USART2（PA2 复用 AF7 发送，115200 8N1；PA3 留给应用或性能测量接收）：V3F 单核和 AMP 模式由 V3F 输出，AMP 下 V5F 的 `wch_log()` 为空操作；V5F 单核模式由 V5F 输出。
4. 按运行模式唤醒 V5F 并启动内核：V3F 单核（`Run_Core == 0`）直接调 `tx_kernel_enter()`；V5F 单核（`Run_Core == 1`）由 V3F 打 `fence iorw, iorw` 屏障后调 `NVIC_WakeUp_V5F(0x00010000)` 唤醒 V5F，随后 V3F 留在 `wfi` 循环中，V5F 启动后进入 `tx_kernel_enter()`；AMP 双核（`Run_Core == 2`）由 V3F 先调 `amp_init()` 初始化共享 RAM（`0x2017F000`）和 IPC，打屏障后唤醒 V5F，两核再各自调 `tx_kernel_enter()`。

## 串口接线

接 WCH-Link 或 USB 转串口模块时：

- `dual-debug`、`dual-release` 和 `dual-user` 都用 PA2 接适配器 RX，共地，115200 8N1。
- 使用本地计时固件做双向应答测试时，再把 PA3 接到适配器 TX。

## 故障现场（`wch_fault`）

`boot.c` 定义了全局结构体 `wch_fault`、软件停机诊断字 `wch_fault_caller` / `wch_fault_detail` 以及 `HardFault_Handler()`、`wch_panic()`、`wch_panic_detail()` 和弱符号钩子 `wch_panic_hook()`。出错时会立即关中断、将现场写入内存后原地死循环，不再操作串口。用 GDB 或 OpenOCD 停核读取 `wch_fault` 可看到 4 个 32 位字段：

- `wch_fault.code`：统一故障码（定义见 [wch_fault.h](../../ports/threadx/qingke/wch_fault.h)）
- `wch_fault.pc`：当时的 `mepc`
- `wch_fault.cause`：当时的 `mcause`
- `wch_fault.status`：当时的 `mstatus`

常见故障码包括 `0x10`（节拍定时器分频不合法）、`0x11`（串口发送超时）、`0x20`（应用层 ThreadX API 失败，真实 `status` 在 `wch_fault_detail`，调用点在 `wch_fault_caller`）、`0xA1`（AMP 对端 5 秒无进展）、`0xE0`（`tx_kernel_enter` 意外返回）、`0xE1`（中断系统栈溢出）和 `0xF0`（进入 HardFault）。其他故障码见[移植说明的排错章节](../../docs/porting.md#九调试排错与常见故障码)。
