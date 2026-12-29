<!-- SPDX-License-Identifier: Apache-2.0
     @file threadx.md
     @brief ThreadX 内核在 WCH 青稞 RISC-V 上的适配情况、实测效果和移植方法。 -->

# ThreadX 内核

## 适配情况

本仓库基于 Eclipse ThreadX `v6.5.2.202603b_rel`，适配沁恒（WCH）32 位青稞（QingKe）RISC-V 全系列 MCU，包括单核系列和 CH32H415 / H416 / H417 双核系列。

ThreadX 官方自带的 `ports/risc-v32/gnu/` 端口在青稞上直接用不了，有三处硬件和工具链差异绕不开：

1. 官方端口不支持单精度硬件浮点（`ilp32f`），编译遇到 `__riscv_float_abi_single` 会直接 `#error`，而青稞 V3F、V4F、V5F 带的是 32 位单精度 FPU。
2. 官方端口假定芯片用 CLINT/PLIC 配单一总异常入口；青稞用的是 PFIC 地址或跳转向量表，原厂启动代码还会通过 CSR `0x804` 打开硬件自动压栈和中断嵌套，和 RTOS 用软件栈帧切任务冲突。
3. CH32H417 是异构双核（V3F + V5F），上电只启动 V3F，需要 V3F 配好时钟和外设中断归属后再唤醒 V5F，两核不能并发改写 RCC。

因此端口代码放在 [ports/threadx/qingke/](../ports/threadx/qingke/README.md)，只复用上游 `tx_port_riscv32_common.h` 的基础类型和临界区宏。调度、节拍和中断绑定共用，寄存器上下文按 ABI 拆成两套：

- `ports/threadx/qingke/i/` 管 32 个通用寄存器（RV32I），按编译器内置宏自动切纯整数（`ilp32`）或单精度硬浮点（`ilp32f`）。可选的 M/U 混合特权级和 PMP 也放在这里，用法见 [M/U 与 PMP 指南](user-mode.md)。
- `ports/threadx/qingke/e/` 管 16 个通用寄存器（RV32E，`ilp32e`），给 V2A、V2C 用，只跑纯整数 M 态。上游 `tx_timer_interrupt.S` 用到了 RV32E 没有的高寄存器，这里改走 C 版节拍入口 `compact_tick.h`。

单核和双核默认都用内核 SysTick 产生 1 kHz 节拍，把硬件 TIM / TMR 留给业务；如果应用要把 SysTick 留给原厂延时或无线协议栈，可以切回硬件定时器。H417 支持 V3F 单核、V5F 单核和双核 AMP 三种跑法：V5F 单核由 V3F 唤醒后进入 `wfi` 休眠；双核 AMP 两核各链接一套独立的 ThreadX，通过 `0x2017F000` 处的 4 KiB 共享 RAM、IPC 和 HSEM 通信。

[targets.json](../manifests/targets.json) 目前登记了 164 个可构建料号（159 个单核 + 5 个双核），依赖版本和 SHA-256 锁定在 [versions.cmake](../manifests/versions.cmake)。按原厂包分组如下：

| 芯片系列 | 型号数 | 内核 | 默认 ISA / ABI | 原厂依赖 | 示例时钟 (MHz) | 可选硬件定时器 |
| --- | ---: | --- | --- | --- | --- | --- |
| CH32H415 / H416 / H417（双核） | 5 | V3F+V5F | `rv32imafc / ilp32f`（可切纯整数） | CH32H417EVT-1.81 | V3F 100 / V5F 400 | SysTick0/1 或 TIM2～7 |
| CH32V303 / V305 / V307 / V317 | 15 | V4F | `rv32imac / ilp32`（可开硬浮点） | CH32V307EVT-3.22 | 默认 HSI 8（NetX 96 / USBX 144） | TIM2～7（V303CB/RB 仅 2～4） |
| CH32V407 / V467 | 7 | V3V | `rv32imac / ilp32`（标量） | CH32V407EVT-1.52 | HSI 20 | TIM2～7 |
| CH32X305 / X315 | 4 | V3F | `rv32imac / ilp32`（可开硬浮点） | CH32X315EVT-1.22 | HSI 20 | TIM2～4（TIM4 为 32 位） |
| CH32L103 / M103 | 7 | V4C | `rv32imac / ilp32` | CH32L103EVT-2.22 | HSI 8 | TIM2～4（TIM4 为 32 位） |
| CH32V203（除 CCT6）/ V208 | 16 | V4B / V4C | `rv32imac / ilp32` | CH32V20xEVT-2.52 | HSI 8 | TIM2～4 |
| CH32V203CCT6 / V205 | 4 | V3B | `rv32imc / ilp32` | CH32V205EVT-1.52 | HSI 8 | TIM2～4（TIM4 为 32 位） |
| CH32M030 | 7 | V3B | `rv32imc / ilp32` | CH32M030EVT-1.72 | HSI 8 | TIM2、3 |
| CH32X033 / X035 / CH643 | 12 | V4C | `rv32imac / ilp32` | CH32X035EVT-2.32 / CH643EVT-2.3 | HSI 48 | TIM2、3 |
| CH32V103 | 4 | V3A | `rv32imac / ilp32` | CH32V103EVT-2.9 | HSI 8 | SysTick(HCLK/8) 或 TIM2～4（C6 仅 2、3） |
| CH32V003 / CH641 | 8 | V2A | `rv32ec / ilp32e` | CH32V003EVT-2.2 / CH641EVT-1.5 | HSI 24 | TIM1、2 |
| CH32M007 / V002 / V004～V007 | 26 | V2C | `rv32ec_zmmul / ilp32e` | CH32V006EVT-1.72 | HSI 24 | TIM1、2 |
| CH564 | 4 | V4J | `rv32imac / ilp32` | CH564MRS-1.0.0（MRS3 模板） | HSI 120 | TMR0～3 |
| CH565 / CH569 | 3 | V3A | `rv32imac / ilp32` | CH569EVT-2.0 | PLL 80 | TMR0～2 |
| CH570 / CH572 | 6 | V3C | `rv32imc / ilp32` | CH572EVT-1.5 | PLL 100 | TMR0 |
| CH571 / CH573 | 7 | V3A | `rv32imac / ilp32` | CH573EVT-2.6 | HSE 8 | TMR0～3（571K 仅 SysTick，571D 仅 0～2） |
| CH581M | 1 | V3C | `rv32imc / ilp32` | CH581MRS-1.0.0（MRS3 模板） | HSI 16 | TMR0～3 |
| CH582 / CH583 | 3 | V4A | `rv32imac / ilp32` | CH583EVT-2.4 | PLL 60 | TMR0～3 |
| CH584～CH587 / CH595 / CH596 | 18 | V3C | `rv32imc / ilp32` | CH585EVT-1.9 / CH587EVT-1.3 / CH595EVT-1.1 | HSI 16 | TMR0～3（595D 仅 0～1，596D 仅 0～2） |
| CH591 / CH592 | 7 | V4C | `rv32imac / ilp32` | CH592EVT-1.9 | PLL 60 | TMR0～3（592D 仅 0～1） |

选型时先看芯片表面完整丝印。CH32V203CCT6（V3B）和 CH32V203C8T6（V4B）连内核都不同，不能只看料号前缀。

## 适配效果

历史离线回归覆盖了全部 164 个目标的 Debug / Release 构建、ELF / BIN 校验和反汇编 ISA 核对，并跑通 4,428 次 Eclipse ThreadX 官方用例仿真。

实板验证已完成 13 块开发板，覆盖 `i/` 和 `e/` 两套端口以及 13 组内核中的 9 组，主回归全部通过：

- `CH32H417QEU6`（V3F+V5F 双核）跑通 V3F 单核、V5F 单核、双核 AMP 和 M/U + PMP + 快速 ECALL，共 6 组预设及稳定性、故障回归。
- 12 块单核开发板（`CH32V307VCT6`、`CH32V317WCU6`、`CH32V003F4P6`、`CH32X035G8U6`、`CH573F`、`CH592F`、`CH582M`、`CH572D`、`CH585M`、`CH32X315MCU6`、`CH32V208WBU6`、`CH32V203G6U6`）的主回归合计 68 组、239 轮、5,685,553 拍零异常，覆盖烧录回读、多次复位、内核 API 压测、外设抢占和栈水位检查。`CH32V307VCT6` 另跑了 5 组 8 轮 M/U 故障与双栈专项。

2 KiB RAM 的 `CH32V003F4P6` 把软件定时器回调放进节拍 ISR 执行后，可以稳定运行单线程 `basic` 和软件定时器 `timer`；RAM 大于 2 KiB 的型号可以运行多线程队列示例。默认开启 `WCH_FAST_SWITCH=ON` 时，线程主动阻塞或让出只保存 callee-saved 寄存器，异步中断仍保存完整帧，各 ABI 栈帧开销如下：

| ABI / 端口 | 完整中断帧 | 快速主动切换帧 | 双帧叠加兜底预算 |
| --- | ---: | ---: | ---: |
| `rv32imafc / ilp32f`（`i/` 单精度） | 272 B | 272 B（只读写用到的槽） | 544 B |
| `rv32imac / ilp32`（`i/` 纯整数） | 144 B | 80 B | 224 B（关快速切换 288 B） |
| `rv32ec / ilp32e`（`e/` RV32E） | 80 B | 32 B | 112 B（关快速切换 160 B） |

`V2C`、`V3B`、`V3V`、`V4J`（CH564）、`CH571K` 的 SysTick，以及 `CH32H417QEU6` 之外的四个 H4 封装，目前只有离线构建和仿真记录，尚未上实板。MRS3 工程已经验证导出和配置核对，还没有在 MRS3 图形界面里完整走完编译和单步调试。

## 如何移植代码到自己的项目中

### 直接从仓库导出 MRS3 工程

如果目标芯片已经在上表里，最快的做法是先用 CMake 编通，再导出一份 MounRiver Studio 3 工程当底板：

```powershell
# 以 CH32V307VCT6 为例，换成你的小写完整料号
$chip = "ch32v307vct6"
$out = "build/examples/$chip-release"
python tools/fetch.py --target $chip
cmake --preset single-release -B $out -DWCH_TARGET=$chip
cmake --build $out
python tools/mrs.py $out --target $chip
```

导出的工程在 `$out/mrs3/` 下，直接打开 `.wvproj`。H417 双核运行 `cmake --preset dual-release` 和 `python tools/mrs.py build/examples/dual-release`，会在 `mrs3/` 下生成 `V3Only`、`V5Only`、`AMP` 三套解决方案。

### 手动搬进已有的裸机 / MRS3 工程

如果手头已经有跑通的 WCH 裸机工程，想把 ThreadX 接进去，按下面 6 步操作。

#### 1. 准备源码文件

- ThreadX 官方源码（`v6.5.2.202603b_rel`）：头文件加 `common/inc` 和 `ports/risc-v32/gnu/inc`（用到其中的 `tx_port_riscv32_common.h`），源文件编入 `common/src/*.c`。如果没定义 `TX_DISABLE_INLINE`，再编入 `ports/risc-v32/gnu/src/tx_thread_interrupt_control.S`；RV32I 如果不用 `WCH_COMPACT_TICK`，再编入 `ports/risc-v32/gnu/src/tx_timer_interrupt.S`。
- 本仓库青稞端口：头文件加 `ports/threadx/qingke/`，编入 `dispatch.c`。上下文子目录按内核二选一，不能两个一起加（符号重名）：32 寄存器内核（V3 / V4 / V5）加 `ports/threadx/qingke/i/` 并编入 `i/context.S`；16 寄存器内核（V2A / V2C）加 `ports/threadx/qingke/e/` 并编入 `e/context.S`。
- 把 `configs/` 加入头文件搜索路径。单核芯片按 RAM 容量在 [tx_user.h](../configs/tx_user.h) 中选择中断栈、空闲栈和最小线程栈的大小。RAM 不超过 8 KiB 时，配置头会定义 `TX_TIMER_PROCESS_IN_ISR`，省掉定时器线程。H4 两核的默认时基在 [ch32h4_timers.h](../configs/ch32h4_timers.h) 中设置。
- 单核芯片的节拍和向量参考 [tick.c](../soc/common/tick.c) 和 [vectors.S](../soc/common/vectors.S)，H4 参考 [soc/ch32h4/](../soc/ch32h4/README.md)。实现 `void wch_tick_init(void)`，在 1 kHz 节拍中断里先清标志，再调用 `_tx_timer_interrupt()`。RV32E 或开启 `WCH_COMPACT_TICK` 时改用 `compact_tick.h` 的 `advance_tick()`。
- 端口异常停机时会调用 `wch_fault.h` 声明的 `wch_panic()` 和 `wch_panic_detail()`。参考 [boards/single/boot.c](../boards/single/boot.c)，在板级代码中实现这两个函数。

#### 2. 改启动汇编

原厂启动汇编进 `main` 前通常往 `mstatus` 写 `0x6088`（或类似带 `MPP=0`、`MPIE=1` 的值），执行 `mret` 后会退到用户态并提前打开中断。ThreadX 在 `main()` 阶段要读写特权寄存器，此时中断栈也还没建好，必须改成机器态（`MPP=11`）且关中断（`MPIE=0, MIE=0`）：单精度硬浮点改成 `0x7800`，纯整数改成 `0x1800`。

原厂启动代码还会往 CSR `0x804`（`INTSYSCR`）写非零值来开硬件压栈和中断嵌套。开启硬件压栈时，RTOS 切换线程栈指针会让 `mret` 出栈错位，进 `main()` 第一行就要关掉：

- 绝大多数青稞内核执行 `__asm__ volatile("csrci mstatus, 8\ncsrw 0x804, zero" ::: "memory");`。
- V3A 内核（CH32V103、CH565 / CH569、CH571 / CH573）没有 `0x804`，改向 `PFIC->CFGR`（`0xE000E048`）写入 `0xFA050003`。

CH571 / CH573 的跳转向量表搬到 RAM 后，跳回 Flash 可能超出 `jal` 范围，需要把向量入口和 `context.S` 一起放进 `.highcode`（RAM）。

#### 3. 改链接脚本（把堆和 ThreadX 内存分开）

原厂链接脚本里 `_sbrk()` 把 `_end` 到栈底的整片 RAM 都交给了 C 库 `malloc`。如果直接把 `_end` 传给 ThreadX，两边同时申请内存会互相覆盖。按下面的布局把 C 库堆和 ThreadX 空闲区分开，各边界保持 16 字节对齐：

```text
低地址                                                             高地址
| .data | .bss | C 库堆 (单核默认 0) |  ThreadX 可用空闲区  | 启动栈 |
               ^                    ^                      ^        ^
             _end               _heap_end             _susrstack _eusrstack
                          __tx_free_memory_start  __tx_free_memory_end
```

`dispatch.c` 会把 `__tx_free_memory_start` 传给 `tx_application_define(void *first_unused_memory)`。不用 `malloc` 时可以把堆设为 0（单核默认 0，H417 默认 4 KiB），但 WCH GCC 自带的 newlib-nano 里部分函数会暗中申请内存——比如首次调用 `rand()` 会申请 24 字节，零堆时申请失败还会向空地址写数据。用到这类库函数要提前留出 1～2 KiB 堆，并按 `boards/single/boot.c` 的 `--wrap=_sbrk` 做有界检查。

H417 双核还要把 V3F 末尾 448 KiB 缩到 444 KiB，留出 `0x2017F000` 处的 4 KiB 作 AMP 共享区，启动栈扩大到 4 KiB。

#### 4. 配齐编译选项和宏

C、汇编、ThreadX 静态库、原厂外设库和链接器必须用同一套 `-march` 和 `-mabi`（如纯整数 `-march=rv32imac -mabi=ilp32`，硬浮点 `-march=rv32imafc -mabi=ilp32f`，V2A `-march=rv32ec -mabi=ilp32e`）。不要只把 `-mabi` 改成 `ilp32` 却留着 `rv32imafc`，关闭 FPU 后一旦编出浮点指令就会触发 HardFault。

编译加上 `-mno-save-restore -msmall-data-limit=0 -ffunction-sections -fdata-sections`，链接加 `-Wl,--gc-sections`。汇编文件扩展名用大写 `.S`，让 GCC 先跑预处理器展开 `frame.h` 和 `WCH_THREADX_IRQ`。

所有编译单元统一传下面这些宏：

- 定义 `TX_INCLUDE_USER_DEFINE_FILE`，启用 `tx_user.h`。
- H4 定义 `WCH_SOC_CH32H4`，只跑一个核时也要加。其他芯片用 `WCH_RAM_KB` 指定 RAM 容量，例如 32 KiB 的芯片定义 `WCH_RAM_KB=32`。内核、中间件和应用都要用同一组宏。
- `TX_DISABLE_INLINE`：推荐，内联关开中断
- `WCH_FAST_SWITCH`：推荐，主动切任务走精简帧
- `WCH_COMPACT_TICK`：RV32E 必加；RV32I 可选，用 C 版节拍入口代替 `tx_timer_interrupt.S`
- `TX_NO_WFI`：可选，空闲循环改 `nop` 不睡 `wfi`（调试 CH5xx 或跑以太网时用到）

#### 5. 接节拍和自己的外设中断

默认用 SysTick 做 1 kHz 时基时，**进入 `tx_kernel_enter()` 后严禁再调用原厂 SDK 的 `Delay_Init` / `Delay_Us` / `Delay_Ms`**（CH569 含 `mDelayuS` / `mDelaymS`），也不要让 BLE 协议栈覆盖 `SysTick_Config`。这些函数会改写或关闭 SysTick，导致系统节拍停振。任务内延时统一用 `tx_thread_sleep()`；必须保留原厂延时时，把 RTOS 时基切到空闲硬件 TIM / TMR。

凡是会调用 ThreadX API、或在 M/U 模式下可能打断用户线程的外设中断，都不能写 `__attribute__((interrupt("WCH-Interrupt-fast")))`。先在原厂启动文件里查准向量名，在大写 `.S` 文件里绑定：

```asm
#include "wch_irq.h"
    WCH_THREADX_IRQ TIM2_IRQHandler, my_timer_isr
```

回调写成普通 C 函数，不加 `interrupt` 或 `naked` 属性，进去先清中断标志，只调允许在 ISR 使用的 ThreadX 接口且等待参数传 `TX_NO_WAIT`：

```c
void my_timer_isr(void)
{
    if (TIM2->INTFR & TIM_UIF)
    {
        TIM2->INTFR = (uint16_t)~TIM_UIF;
        ULONG msg = 1;
        (void)tx_queue_send(&my_queue, &msg, TX_NO_WAIT);
    }
}
```

线程栈数组都要加 `_Alignas(16)`。主动切换在刚减完 `sp`、还没关中断的两拍窗口里可能刚好撞上中断，两份栈帧会叠在一起，因此每个线程栈至少要先把上面表里的“双帧叠加兜底预算”（如单精度 544 B、纯整数 224 B）留出来，再加上函数调用深度和 ThreadX API 栈消耗；RAM 宽裕的片子建议业务线程直接给 1～2 KiB。

`main()` 配完时钟、关掉硬件压栈后调用 `tx_kernel_enter()`。线程、队列和信号量都在 `void tx_application_define(void *first_unused_memory)` 里创建，此时调度器尚未启动，不能阻塞等待。

#### 6. 双核 H417 和排错速查

H417 两核共用 RCC，外设时钟和 `NVIC_SetAllocateIRQ()` 要由 V3F 在唤醒 V5F 前一次性配完。烧录时，V5F 单核烧合并好的 `v5f_pair.bin`，双核 AMP 烧 `amp_pair.bin`（V5F 位于文件偏移 `0x10000`），都从 Flash 0 地址写入，不要把 `v5f.bin` 单独烧到 0 地址。AMP 下两核不能传递对方核的 ThreadX 句柄，跨核通信走共享内存 + IPC + HSEM（参考 `soc/ch32h4/amp.c`）。

板子卡住时停核查 `wch_fault`（H417 为 `wch_fault.code`）、`wch_fault_caller`（用 `addr2line` 反查源码行）和 `wch_fault_detail`（附加错误码），完整定义见 `ports/threadx/qingke/wch_fault.h`：

| 故障码 | 含义 | 先查什么 |
| --- | --- | --- |
| `0x10` | 时钟频率核对失败或算不出节拍分频 | 晶振、PLL 和 `wch_timer_hz` |
| `0x20` | 应用层 ThreadX API 返回非预期错误 | `wch_fault_detail` 是原始返回值，`wch_fault_caller` 是调用点 |
| `0xA1`～`0xA3` | H417 AMP 握手超时（5 秒）或共享区校验失败 | 对端核是否启动、两边有没有定期调用 `amp_poll()` |
| `0xE0` | `tx_kernel_enter()` 意外返回 | 调度器初始化异常 |
| `0xE1` | 中断栈底 `0xA5A5A5A5` 哨兵被改写 | ISR 回调或 `TX_TIMER_PROCESS_IN_ISR` 爆栈，调大 `WCH_IRQ_STACK_BYTES` |
| `0xE2` / `0xE3` | M/U CSR 锁定或 PMP 读回不一致 | 核级硬件支持与 PMP 区域对齐（见 [M/U 指南](user-mode.md)） |
| `0xE6` | ThreadX 检测到线程栈异常 | `wch_fault_detail` 为出错的 `TX_THREAD *` 地址 |
| `0xEF` / `0xF0` | 硬件 HardFault 或 NMI | 读 `mepc` 和 `mcause`，核对是否误开硬件压栈、混编 FPU 或踩空指针 |

实板调试还有三处型号差异需要留意：CH5xx 无线系列（已在 CH573F 复现）在空闲执行 `wfi` 后可能阻断无独立复位脚的 SDI 调试口，在线调试时可传 `-DTX_NO_WFI=ON`，已经锁住时通过 ISP 或断电清片恢复；CH32V307 用 WCH-LinkE 重连运行中的 OpenOCD 会话时，系统时钟可能被切到 PLL 导致 SysTick 跑快约 15 倍，可查 `RCC->CFGR0 & RCC_SWS`，调试尽量在同一会话内先 `reset halt` 再 `resume`；CH581M、CH584、CH592 读芯片识别值都可能返回 `0x92`，烧录前要核对芯片丝印。
