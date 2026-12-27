<!-- SPDX-License-Identifier: Apache-2.0
     @file single.md
     @brief 单核青稞的型号、依赖、上下文、启动和节拍选择。 -->

# 单核青稞怎么用 ThreadX

先看芯片上的完整丝印。比如开发板只写了“V307R”，得再看一眼芯片是不是 CH32V307RCT6。CH32V203CCT6 和 CH32V203C8T6 连内核都不同，不能只看前面的数字。

[单核示例](../examples/single/README.md)能直接构建。想知道某个料号选了什么参数，运行 `python tools/fetch.py --list-targets`，再到 [targets.json](../manifests/targets.json) 查它对应的 `profiles`。下面按原厂包分组。时钟是示例的运行频率，编号是这一组能选的定时器并集。每个封装具体能用哪些，看 [routes()](../tools/single/prepare.py) 和构建生成的 `device/wch_device.h`。

| 芯片 | 型号数 | 内核 | 原厂依赖 | 时钟 / MHz | 默认时基 | 可选硬件定时器编号 |
| --- | ---: | --- | --- | --- | --- | --- |
| CH32L103、CH32M103 | 7 | V4C | [CH32L103EVT-2.22](https://www.wch.cn/downloads/CH32L103EVT_ZIP.html) | HSI 8 | SysTick | 2、3、4 |
| CH32M030 | 7 | V3B | [CH32M030EVT-1.72](https://www.wch.cn/downloads/CH32M030EVT_ZIP.html) | HSI 8 | SysTick | 2、3 |
| CH32V003 | 4 | V2A | [CH32V003EVT-2.2](https://www.wch.cn/downloads/CH32V003EVT_ZIP.html) | HSI 24 | SysTick | 1、2 |
| CH32M007、CH32V002、CH32V004、CH32V005、CH32V006、CH32V007 | 26 | V2C | [CH32V006EVT-1.72](https://www.wch.cn/downloads/CH32V006EVT_ZIP.html) | HSI 24 | SysTick | 1、2 |
| CH32V103 | 4 | V3A | [CH32V103EVT-2.9](https://www.wch.cn/downloads/CH32V103EVT_ZIP.html) | HSI 8 | SysTick（HCLK/8） | 2、3、4 |
| CH32V203CCT6、CH32V205 | 4 | V3B | [CH32V205EVT-1.52](https://www.wch.cn/downloads/CH32V205EVT_ZIP.html) | HSI 8 | SysTick | 2、3、4 |
| CH32V203（除 CCT6）、CH32V208 | 16 | V4B、V4C | [CH32V20xEVT-2.52](https://www.wch.cn/downloads/CH32V20xEVT_ZIP.html) | HSI 8 | SysTick | 2、3、4 |
| CH32V303、CH32V305、CH32V307、CH32V317 | 15 | V4F | [CH32V307EVT-3.22](https://www.wch.cn/downloads/CH32V307EVT_ZIP.html) | 默认 HSI 8，[V307 和 V317 的 NetX Duo](../examples/single/README.md#netx-duo-直连回显) 用 HSE 倍频至 96，[CH32V317WCU6 的 USBX](../examples/single/README.md#usbx-高速虚拟串口) 用 HSE 倍频至 144 | SysTick | 2、3、4、5、6、7 |
| CH32V407、CH32V467 | 7 | V3V | [CH32V407EVT-1.52](https://www.wch.cn/downloads/CH32V407EVT_ZIP.html) | HSI 20 | SysTick | 2、3、4、5、6、7 |
| CH32X033、CH32X035 | 8 | V4C | [CH32X035EVT-2.32](https://www.wch.cn/downloads/CH32X035EVT_ZIP.html) | HSI 48 | SysTick | 2、3 |
| CH32X305、CH32X315 | 4 | V3F | [CH32X315EVT-1.22](https://www.wch.cn/downloads/CH32X315EVT_ZIP.html) | 复位 HSI 20 | SysTick | 2、3、4 |
| CH564 | 4 | V4J | CH564MRS-1.0.0 | HSI 120 | SysTick | 0、1、2、3 |
| CH565、CH569 | 3 | V3A | [CH569EVT-2.0](https://www.wch.cn/downloads/CH569EVT_ZIP.html) | PLL 80 | SysTick | 0、1、2 |
| CH570、CH572 | 6 | V3C | [CH572EVT-1.5](https://www.wch.cn/downloads/CH572EVT_ZIP.html) | PLL 100 | SysTick | 0 |
| CH571、CH573 | 7 | V3A | [CH573EVT-2.6](https://www.wch.cn/downloads/CH573EVT_ZIP.html) | HSE 8 | SysTick | 0、1、2、3（CH571K 仅 SysTick） |
| CH581M | 1 | V3C | CH581MRS-1.0.0 | HSI 16 | SysTick | 0、1、2、3 |
| CH582、CH583 | 3 | V4A | [CH583EVT-2.4](https://www.wch.cn/downloads/CH583EVT_ZIP.html) | PLL 60 | SysTick | 0、1、2、3 |
| CH584、CH585 | 7 | V3C | [CH585EVT-1.9](https://www.wch.cn/downloads/CH585EVT_ZIP.html) | HSI 16 | SysTick | 0、1、2、3 |
| CH586、CH587 | 7 | V3C | [CH587EVT-1.3](https://www.wch.cn/downloads/CH587EVT_ZIP.html) | HSI 16 | SysTick | 0、1、2、3 |
| CH591、CH592 | 7 | V4C | [CH592EVT-1.9](https://www.wch.cn/downloads/CH592EVT_ZIP.html) | PLL 60 | SysTick | 0、1、2、3 |
| CH595、CH596 | 4 | V3C | [CH595EVT-1.1](https://www.wch.cn/downloads/CH595EVT_ZIP.html) | HSI 16 | SysTick | 0、1、2、3 |
| CH641 | 4 | V2A | [CH641EVT-1.5](https://www.wch.cn/downloads/CH641EVT_ZIP.html) | HSI 24 | SysTick | 1、2 |
| CH643 | 4 | V4C | [CH643EVT-2.3](https://www.wch.cn/downloads/CH643EVT_ZIP.html) | HSI 48 | SysTick | 2、3 |

表中的 EVT 链接指向沁恒发布页。下载用的文件地址和 SHA-256 都在[版本清单](../manifests/versions.cmake)。官网可能用新包替换旧文件，摘要不一致时先确认版本和差异，不能跳过校验。CH596 沿用 [CH595 的例程](https://www.wch.cn/products/CH596.html)。

CH564 和 CH581M 目前用 MounRiver Studio 3 随附的原厂 NoneOS 模板。两项的 `1.0.0` 取自模板里的启动文件版本，ZIP 摘要另行锁定。它们没有用其他型号的 EVT 冒充。CH581M 的向量、时钟和芯片识别值都要单独处理。安装位置和下载方式见[工具说明](../tools/README.md)。

## 启动时发生了什么

1. CMake 按料号选原厂启动汇编、链接脚本和时钟例程。[prepare.py](../tools/single/prepare.py) 核对原厂输入，修改副本放在构建目录的 `device/`。如果原厂初始化顺序或替换位置变了，会在配置时停下来。
2. 复位代码初始化 `gp` 和 `sp`，搬运数据、清零 BSS，按原厂顺序准备向量和时钟。先关 MIE 与 MPIE，不让第一拍落在中断栈建立之前。由软件保存现场，关闭硬件压栈和嵌套：V3A 没有 `0x804`，改为向 `PFIC->CFGR`（`0xE000E048`）写入 `0xFA050003` 关闭硬件压栈和嵌套，其余系列清零 `0x804`。
3. [boot.c](../boards/single/boot.c) 读回时钟设置，检查是否与选定频率一致，再调用 `tx_kernel_enter()`。这只能检查寄存器配置，晶振有没有起振、频率准不准还要在板上量。CH570、CH571、CH572、CH573、CH582、CH583、CH591、CH592 需核对板上的 32 MHz 高频晶振和原厂时钟电路。CH565、CH569 需按原厂 PLL 电路接线。
4. [dispatch.c](../ports/threadx/qingke/dispatch.c) 初始化独立中断栈、空闲线程帧和 ThreadX 可用内存。`wch_tick_init()` 清外设和 PFIC 的旧标志，配置节拍。应用创建好对象，首次调度从就绪线程的帧恢复，最后通过 `mret` 打开中断。

V3A 用跳转向量，其他单核目标用地址表。CH571、CH573 的跳转表搬到 RAM 后，跳往 Flash 可能超过 `jal` 的范围，入口和上下文汇编也一起放入 RAM。无线系列的代码搬运要保留原厂的 `.highcode` 语义。CH595、CH596 的向量留在 Flash，按原厂要求对齐。具体地址以 ELF 和链接文件为准。

## 栈帧和编译选项

| 内核 | 默认 ISA 与 ABI | 现场选择 |
| --- | --- | --- |
| V2A | `rv32ec / ilp32e` | [qingke/e/](../ports/threadx/qingke/e/README.md)，16 个通用寄存器 |
| V2C | `rv32ec_zmmul / ilp32e` | 同一端口，可用整数乘法，不依赖硬件除法 |
| V3B、V3C | `rv32imc / ilp32` | [qingke/i/](../ports/threadx/qingke/i/README.md)，32 个通用寄存器，不发出原子扩展指令 |
| V3A、V3V、V4A、V4B、V4C、V4J | `rv32imac / ilp32` | 只保存整数现场，V3V 不启用向量 |
| V3F、V4F | `rv32imac / ilp32` | 可用 `-DWCH_INTEGER_ONLY=OFF` 切成 `rv32imafc / ilp32f`，中断同时保存浮点寄存器和 FCSR |

新单核目标默认纯 M 态、整数 ABI（`WCH_USER_MODE=OFF`、`WCH_PMP=OFF`）。支持 U 态的青稞 RV32I 内核（`V4F`、`V4C`、`V4A`、`V4B`、`V3B`、`V3C`、`V3F`、`V3V`）可按需开启 `-DWCH_USER_MODE=ON`，其中具备 4 区域硬件 PMP 的型号（除 `V4B`、`V3B`）可同时开启 `-DWCH_PMP=ON`；`CH564`（`V4J`）暂标记 TBD，`V2A`/`V2C`/`V3A` 硬件仅支持 M 态。详细布局、核级支持表与真机结论见 [M/U 与 PMP 速查](user-mode.md)。应用、端口、ThreadX 和参与链接的库必须使用兼容的指令集和调用约定。纯整数镜像里也不能在手写汇编或 ISR 偷用 FPU。

`WCH_FAST_SWITCH` 默认开。线程主动让出时可按调用约定使用短帧，中断随时可能落在一条普通指令后，必须保留完整现场。恢复时看目标线程的帧类型。用 `-DWCH_FAST_SWITCH=OFF` 可以将两条路径都切到完整帧。

## 定时器怎么换

单核默认使用内核 **SysTick**（`WCH_TIM=auto` / `systick`，生成头文件内宏值 `WCH_TIM_SYSTICK = 255`）作为 1 kHz RTOS 时基，释放全部硬件 TIM/TMR 给应用外设。

> [!WARNING]
> **使用 SysTick 作为 RTOS 时基时，严禁在内核启动后调用原厂 SDK 的 SysTick 延时函数**（`debug.c` 里的 `Delay_Init` / `Delay_Us` / `Delay_Ms`，以及 CH569 `CH56x_sys.c` 里的 `mDelayuS` / `mDelaymS`），也不要在 BLE 协议栈初始化中覆盖 `SysTick_Config`。这些函数会改写 `SysTick->CTLR / CNT / CMP / SR` 并关闭计数，直接导致 RTOS 节拍停振或调度异常。任务内延时请改用 `tx_thread_sleep()`；若业务必须使用原厂 SDK 延时或将 SysTick 留给 BLE TMOS，请通过 `-DWCH_TIM=<硬件定时器编号>` 切回硬件 TIM/TMR。

下面把 CH32V307RCT6 的节拍改用硬件 TIM7：

```powershell
cmake --preset single-release -B build/examples/v307-tim7 -DWCH_TARGET=ch32v307rct6 -DWCH_TIM=7
cmake --build build/examples/v307-tim7
```

`WCH_TIM` 支持 `auto`（默认 SysTick）、`systick`（或 `255`）及各芯片允许的硬件定时器编号。配置阶段把它写进生成的 `device/wch_device.h`，C 和预处理汇编共用这一份。外部工程要用宏覆盖时，驱动和向量汇编都要定义同一个 `WCH_TIM`。切换后重新配置、编译、导出工程。

- [soc/single/tick.c](../soc/single/tick.c) 按硬件选择 SysTick 的计数和中断确认方式。
  - 除 V3A 外的单核型号使用 `CTLR = 0x0F`（自动重装 + HCLK + 开中断 + 使能）和 `SR` bit 0 标志（写 0 清零）。
  - CH565、CH569、CH571、CH573（V3A）使用 `CTLR = 0x107`（`RELOAD | CLKSOURCE | TICKINT | ENABLE`）和 `CNTFG` bit 1（`CNTIF`，写 0 清零，保留 bit 0 `SWIE`）。
  - CH32V103（V3A）的 SysTick 以 `HCLK / 8` 连续计数，无自动重装和 `SR` 标志。默认 HCLK 为 8 MHz，首次比较值为 999，此后每拍在上次比较值上加 1000，避免把中断响应延迟累加到周期中。读取 64 位 `CNT` 时先后两次核对高字，更新 `CMP` 时先将最高字节置为 `0xFF`，逐字节写入其余部分，最后提交最高字节。
  - CH32V103 每次中断只向 ThreadX 交付一拍。若写完 `CMP` 时下一拍也已到期，驱动通过 PFIC 再挂起 SysTick。提前或重复到达的中断不会推进节拍。仿真已覆盖迟到补拍和低 32 位进位，实际时基精度及补挂行为仍需上板核对，也可用 `-DWCH_TIM=2` 切换到 TIM2 做对照。
  - CH564 的 `SystemInit()` 在复位阶段会短暂用 `Delay_Us` 等待时钟稳定，进入 `tx_kernel_enter()` 后 `wch_tick_init()` 会重置并接管 SysTick；内核启动后应用仍禁止调用 `Delay_*`。
- CH32V303CBT6、CH32V303RBT6 没有 TIM6、TIM7，按 [CH32V307DS0 表 1-1-1](https://www.wch.cn/downloads/CH32V307DS0_PDF.html) 仅开放 TIM2～4。共用启动文件里能找到向量名，不能据此认定芯片上有这个定时器。
- [CH32V103DS0](https://www.wch.cn/downloads/CH32V103DS0_PDF.html) 第 2 页列出 C6T6 只有两个通用定时器。该型号只开放 TIM2、TIM3，C8 和 R8 另可选 TIM4。
- CH32V006 等型号的精简 TIM3 无法提供这里需要的更新中断，保留 TIM2。CH32L103、CH32V205 和 CH32X315 的 TIM4 使用专门的 32 位重装字段。
- CH571K 仅支持 SysTick（`auto` / `systick`）。CH570、CH572 的 TMR 使用共用入口。CH592D、CH595D 仅开放 0、1。CH571D、CH591D、CH596D 仅开放 0～2。
- 普通 TIM 先分到 1 MHz，每 1000 个计数触发一次，更新标志写零清除。TMR 按实际系统频率设置周期，周期标志写一清除。回调发现没有到期标志时直接返回，避免多计一拍。

要增加其他外设中断，在 `.S` 里按 [vectors.S](../soc/single/vectors.S) 的写法调用 `WCH_THREADX_IRQ 向量名, C函数名`。向量名以本型号的启动文件为准。C 回调先确认并清掉中断源，再调用允许在 ISR 中使用的 ThreadX 服务，等待参数用 `TX_NO_WAIT`。不要再加 `interrupt` 属性或自行开启嵌套。

## 小内存和分区

[单核示例](../examples/single/README.md)中，纯 M 态默认的 `basic` 只建一个工作线程。2 KiB RAM 的型号也能运行 `timer`，双线程的 `queue` 要求 RAM 大于 2 KiB。各档中断栈、空闲栈和软件定时器回调位置见[单核配置表](../configs/single/README.md)，选用 M/U 时注意 10～12 KiB 型号的回调改在节拍 ISR 中执行，不能阻塞。RV32E 缺少上游节拍汇编需要的高寄存器，用 [C 版入口](../ports/threadx/qingke/compact_tick.h)，到期处理和时间片切换仍由上游内核完成。

内存清单给的是这个工程允许使用的范围。比如 CH32V307RCT6 先按 128 KiB Flash、32 KiB RAM 落位，兼容多种分区。CH32V407 系列跳过 RAM 开头 1 KiB。CH573 系列普通 RAM 从 `0x20003800` 开始。CH569 不把 RAMX 当成普通堆栈。CH565M 的模板和同系列链接脚本容量不同，暂取较小的 32 KiB 程序空间。调整分区前要核对实际芯片和选项字节，工具不会自动改它们。

## 运行不起来时先看哪儿

- 调试器断在 `handle_reset` 或 `SystemInit`，先检查复位入口、外部晶振和数据搬运。`wch_fault == 0x10`（`WCH_FAULT_CLOCK`）表示频率回读不符，`wch_fault_detail` 保存根据时钟寄存器算出的频率（Hz）。
- `wch_ticks` 不动，先核对 `wch_tick_config` 四个字，依次为定时器编号、IRQ、分频前的时钟频率、每秒节拍数，再看 PFIC 使能、外设标志和 `mtvec`。节拍在走但 `example_count` 不动，按[当前示例](../examples/single/README.md)检查工作线程、定时器回调或队列收发。
- CH32V307VCT6 用 WCH-LinkE 2.23 重新连接 OpenOCD 后，曾观测到系统时钟切到 PLL，SysTick 仍按 8 MHz 配置，节拍快约 15 倍。排查时读 `RCC->CFGR0 & RCC_SWS`，默认 HSI 应为 `0x00`，PLL 为 `0x08`。`SystemCoreClock` 和 `wch_timer_hz` 可能仍是启动时的值。先保存现场，再在同一连接中执行 `reset halt` 和 `resume`，后续采样只用 `halt` 和 `resume`，计时扣除停核时长。
- [示例公共代码](../examples/example.h)在创建应用对象前用 `tx_thread_stack_error_notify()` 注册线程栈错误通知。`wch_fault == 0xE6` 表示 ThreadX 检测到线程栈异常，`wch_fault_detail` 保存出错线程的 `TX_THREAD` 地址。`0xE1` 则表示中断栈底保护字损坏。
- 示例中经 `example_check()` 检查的 M 态 API 调用失败时，`wch_fault` 为 `0x20`，`wch_fault_detail` 保存返回状态，`wch_fault_caller` 保存调用方返回地址（可用 `addr2line` 反查）。其他故障码见 [wch_fault.h](../ports/threadx/qingke/wch_fault.h)。`0xE0` 表示 `tx_kernel_enter()` 意外返回，`0xE2`/`0xE3` 对应 M/U CSR 或 PMP 读回失败。遇到 `0xEF`/`0xF0` 时读 `wch_fault_mepc` 和 `wch_fault_mcause` 定位异常。产品固件可定义同名强符号 `wch_panic_hook()` 接管软件停机前的保护或复位动作。
- CH5xx 无线系列在空闲线程执行 `wfi` 后可能阻断无独立复位脚的 SDI 调试连接（在 CH573F 上已复现）。若使用调试器在线暂停或采样普通示例，配置时可传 `-DTX_NO_WFI=ON` 改为空闲开中断轮询；若已卡住调试口，先通过 ISP 或断电清全片 Flash 恢复。

## 需要使用 malloc 时

默认只用静态对象，`WCH_LIBC_HEAP_SIZE` 为 0。要给 C 库留 2 KiB，在新的构建目录配置时传 `-DWCH_LIBC_HEAP_SIZE=2048`。链接脚本把 BSS 末尾和堆大小向上按 16 字节对齐，`_end` 到 `_heap_end` 归 C 库，`_heap_end` 到 `_susrstack` 才归 ThreadX。预留越多，`tx_application_define` 收到的首个可用地址就越靠后。

链接参数 `--wrap=_sbrk` 将 newlib 的申请转到 [boot.c](../boards/single/boot.c) 中的有界实现，超出预留区会失败。只在初始化或线程中分配。这个入口保护堆顶的移动，多个线程共用 `malloc` 时还需要相应的 newlib 分配器锁。应用层可以选用 ThreadX 字节池或块池。

有些库函数会间接申请内存。例如随 WCH GCC 12.2.0 使用的 newlib nano，第一次调用 `rand()` 会申请 24 字节保存状态。零堆时申请失败，这版库接着就会向空地址写数据。用到这类函数要提前留出 C 库堆，并把分配器的管理开销一起算进去。

## 下载和 IDE 的限制

CH32V317WCU6 的 [USBX 单口预设](../cmake/single/README.md#usbx-设备)可导出 MRS3 工程。双口预设需要分开编译并隔离两套 USBX 设备栈，当前请用 CMake 构建。

CH581M、CH584 和 CH592 都可能返回 `0x92`，不能只凭系列号选择目标。先核对芯片丝印、容量和程序区布局，再将对应构建目录的 `single.bin` 写到程序区偏移 `0`，回读比对一致后再复位运行。操作见[原厂工具烧录](../tools/README.md#用原厂工具烧录)。

本机 MRS3 的 NoneOS 目录里缺少 CH32M030K9U7、CH32V203C6U6、CH32V203K8U7、CH32V407KEU6、CH586M、CH586X、CH592A、CH596D 的同名模板。这些工程会提示核对 IDE 器件识别。导出器不会借用其他封装的料号。

调试线制按芯片分别选择。V2、CH32M030、CH32V205（含 CH32V203CCT6）、CH32V407/467、CH32X305/315、CH564 以及 CH572、CH585、CH587 这几组模板先选单线，其他组先选双线。CH581M 归入 CH585 的模板。V307、CH592X 和 CH583M 按双线接。对支持切换的型号，先核对板上的接线和 ISP 选项。导出工程只设置 IDE 的调试选项，不会改芯片的选项字节。
