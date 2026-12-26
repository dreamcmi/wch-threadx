<!-- SPDX-License-Identifier: Apache-2.0
     @file porting.md
     @brief CH32H417 移植 ThreadX 的完整过程：启动改造、内存布局、上下文切换、中断接入与双核 AMP。 -->

# CH32H417 移植 ThreadX 详细说明

本文按实际操作顺序，说明将 ThreadX（`v6.5.2.202603b_rel`）移植到沁恒 CH32H417QEU6（基于 `CH32H417EVT-1.81`）的关键改动，包括不用官方端口的原因、原厂启动与链接脚本的调整、上下文切换、外设中断接入、双核 AMP 通信和排错方法。

如果只想先编译烧录看现象，直接看[根目录快速上手](../README.md#先跑起来)。工程按四层组织：

| 层级 | 目录 / 文件 | 负责内容 |
| --- | --- | --- |
| 处理器端口层 | [ports/threadx/qingke/](../ports/threadx/qingke/README.md) | 栈帧布局、寄存器保存恢复、首次调度、主动切换、中断统一入口 |
| 芯片支持层 | [soc/dual/](../soc/dual/README.md) | TIM 节拍驱动、中断向量绑定、双核 IPC/HSEM 通信 |
| 板级引导层 | [boards/dual/boot.c](../boards/dual/boot.c) | 关硬件压栈、配时钟、分配双核中断、唤醒 V5F、串口日志和故障现场 |
| 配置与构建 | [configs/dual/](../configs/dual/README.md)、[H417 构建](../cmake/dual/README.md) | 节拍频率、定时器编号、ABI 开关、生成原厂启动和链接脚本的构建副本 |

## 一、为什么不能直接用 ThreadX 官方 RISC-V 端口

Eclipse ThreadX 的 `ports/risc-v32/gnu/` 自带一套 RISC-V32 端口，但在 CH32H417 上有三处不兼容：

1. 官方端口不支持单精度硬件浮点（`ilp32f`）。`third_party/threadx-6.5.2.202603b_rel/ports/risc-v32/gnu/inc/tx_port.h` 里遇到 `__riscv_float_abi_single` 会直接 `#error`，它只支持软浮点（`ilp32`）或双精度硬件浮点（`ilp32d`）。CH32H417 的 V3F 和 V5F 带的是 32 位单精度 FPU（`rv32imafc / ilp32f`），想用硬件浮点就必须自己写栈帧和切换汇编。
2. 中断控制器和入口模式不同。标准端口假设使用 CLINT/PLIC 配单一异常入口（`mtvec` 设为直跳模式，统一进总入口再读 `mcause` 分发）。青稞内核使用沁恒的 PFIC，原厂启动代码把 `mtvec` 低两位设为 `3`（向量表按绝对地址跳转），还默认通过 CSR `0x804` 打开了硬件自动压栈和中断嵌套，与 RTOS 用软件栈帧切换线程冲突。
3. CH32H417 是异构双核芯片。上电只从 Flash 地址 `0` 启动 V3F（默认 100 MHz），V5F（默认 400 MHz，位于 Flash `0x10000`）要等 V3F 配好时钟和外设中断归属后再唤醒。两核共用 RCC 时钟寄存器和外设中断分配，不能各自并发修改。

因此这套移植只复用上游 `tx_port_riscv32_common.h` 里的基本类型和临界区宏，把上下文切换、调度分发和外设向量入口交给 [ports/threadx/qingke/](../ports/threadx/qingke/README.md) 接管，同时支持单精度浮点（默认）和纯整数（`WCH_INTEGER_ONLY=ON`）两套 ABI，V3F 与 V5F 共用同一份端口代码。

## 二、不动原厂文件，改造启动汇编和链接脚本

仓库保留 `third_party/` 下的原厂文件。[fetch.py](../tools/fetch.py) 每次都会校验 SHA-256。[H417 的 dual_image()](../cmake/dual/images.cmake) 在配置阶段读入启动汇编和链接脚本，按规则替换后将副本写入构建目录。

这样升级 EVT 版本时不会丢改动；替换前也带有格式校验，如果新版 EVT 改了原厂写法，CMake 会直接报错提示核对。

### 1. 启动汇编最关键的改动：`mstatus` 的 `0x6088`

原厂 `startup_ch32h417_v3f.S` 和 `startup_ch32h417_v5f.S` 搬完代码段、清完 `.bss` 后，进 `main` 之前有这样一段：

```asm
    /* Enable interrupt nesting and hardware stack */
    li t0, 0x07          /* V5F 里是 0x0F */
    csrw 0x804, t0
    /* Enable floating point and global interrupt, configure privileged mode */
    li t0, 0x6088
    csrw mstatus, t0
    ...
    la t0, main
    csrw mepc, t0
    mret
```

把 `0x6088` 按位拆开，可以看到两处不适合 RTOS 的设置：

- `bit 14:13`（`FS`）= `11`（`0x6000`）：打开硬件浮点。
- `bit 12:11`（`MPP`）= `00`：用户态（U-mode）。
- `bit 7`（`MPIE`）= `1`（`0x0080`）：执行 `mret` 时会把 `MPIE` 搬到 `MIE`，也就是一进 `main` 就打开全局中断。
- `bit 3`（`MIE`）= `1`（`0x0008`）。

ThreadX 临界区和上下文切换要频繁读写 `mstatus`、`mepc`，退到 U 态执行特权指令会直接触发异常；而进 `main` 时中断栈、时钟和外设还没初始化，提前开中断也很危险。`CMakeLists.txt` 因此在构建目录里把 `0x6088` 替换掉：

- 默认单精度模式换成 `0x7800`（`FS=11` 开浮点，`MPP=11` 保持机器态，`MPIE=0, MIE=0` 保持关中断）。
- 纯整数模式（`WCH_INTEGER_ONLY=ON`）换成 `0x1800`（`FS=00` 关闭浮点单元，`MPP=11` 保持机器态，同样关中断）。

这样 `mret` 跳到 `main` 后，CPU 处于机器态且全局中断关闭。开启性能测量（`WCH_PROFILE=ON`）时，构建脚本还会在 `la sp, _eusrstack` 后面插一段循环，把整个启动栈填成 `0xA5A5A5A5`，方便事后扫描启动栈水位。

### 2. 链接脚本改造：划出双核共享区并隔离 C 库堆

原厂 `Link_v3f.ld` 和 `Link_v5f.ld` 采用“零等待 Flash 存镜像，上电搬到 RAM 运行”的布局，两核地址分布如下：

| 区域 | V3F | V5F | 说明 |
| --- | --- | --- | --- |
| `FLASH` | `0x00000000`，64 KiB | `0x00010000`，128 KiB | 存放固件（LMA） |
| `RAM_CODE` | `0x20100000`，64 KiB | `0x200A0000`，128 KiB（ITCM） | 向量表、代码、只读常量（VMA） |
| `RAM_LOAD` | `0x20110000`，256 B | `0x200C0200`，256 B | 上电搬运代码 `.load` 段 |
| `RAM` | `0x20110100`，`444K - 256` | `0x200C0300`，`256K - 512 - 256`（DTCM） | `.data`、`.bss`、堆、空闲区、启动栈 |
| AMP 共享区 | `0x2017F000`，4 KiB | （通过同一地址访问） | 从 V3F 原厂 `448K` 末尾划出的 4 KiB |

链接脚本做了三处修改：

1. 给 V3F 末尾留出 4 KiB 共享 RAM。把原厂 `Link_v3f.ld` 里的 `(448K-256)` 改为 `(444K-256)`，把 `0x2017F000 ~ 0x2017FFFF` 留给双核 AMP 共享结构体，并加 `ASSERT(_eusrstack == 0x2017F000, ...)` 防止 V3F 启动栈踩进共享区。
2. 将启动栈扩大到 4 KiB。把 `__stack_size = 2048;` 改为 `4096;`，给复位初始化和 `tx_kernel_enter()` 前期留足空间。
3. 把 C 库堆和 ThreadX 空闲内存分开。原厂 `debug.c` 的 `_sbrk()` 把 `_end` 到 `_heap_end` 之间的整片 RAM 都拿给 `malloc`，且原厂脚本中 `_heap_end` 紧挨着启动栈底 `_susrstack`。如果按传统做法直接把 `_end` 传给 ThreadX 当 `first_unused_memory`，一旦同时用到 `malloc` 和 ThreadX 内存池，两边就会互相覆盖。构建脚本将相关符号重新对齐到 16 字节：

```text
低地址                                                              高地址
| .data | .bss | C 库堆 (默认 4 KiB) |   ThreadX 可用空闲区   | 启动栈 (4 KiB) |
               ^                     ^                       ^                ^
             _end                _heap_end             _susrstack       _eusrstack
                           __tx_free_memory_start   __tx_free_memory_end
```

C 库堆大小通过 `-DWCH_LIBC_HEAP_SIZE=4096` 调整（不用 `malloc` 可以设为 `0`）。脚本里还加了两条 `ASSERT`，保证 `_ebss <= _end <= _heap_end` 且 `__tx_free_memory_start < __tx_free_memory_end`，RAM 溢出会在链接期直接报错。

### 3. 编译选项说明

[青稞端口的构建配置](../cmake/ports/qingke.cmake) 让 C、汇编和链接目标共用同一个 `abi` 接口库。

- 默认使用 `-march=rv32imafc -mabi=ilp32f`，纯整数模式使用 `-march=rv32imac -mabi=ilp32`，保证内核、EVT 驱动、应用、启动代码和 C 运行库不会混编。
- `-mno-save-restore` 关掉 GCC 的公共压栈出栈跳板（`__riscv_save_*` / `__riscv_restore_*`），便于栈帧回溯并避免意外跳转。
- `-msmall-data-limit=0` 禁止把零碎全局变量放进 `.sdata` 做 `gp` 相对寻址。
- `-ffunction-sections -fdata-sections` 配合 `-Wl,--gc-sections` 裁掉未用到的 EVT 驱动和 ThreadX 函数。

## 三、板级启动与双核初始化（`boot.c`）

复位后启动汇编执行 `mret` 进入 [boards/dual/boot.c](../boards/dual/boot.c) 的 `main()`。

```c
__asm__ volatile("csrci mstatus, 8\ncsrw 0x804, zero" ::: "memory");
```

1. 进门先关中断并清零 `0x804`（青稞 `INTSYSCR`）。原厂启动汇编往 `0x804` 写了 `0x07`（V3F）或 `0x0F`（V5F），打开了硬件自动压栈（HPE）和硬件中断嵌套（INESTEN）。RTOS 中断退出时可能会切到另一个线程，如果硬件往隐藏栈压了一半寄存器、软件又把 `sp` 换成了别的线程栈，`mret` 出栈就会错位。把 `0x804` 清零后，所有中断现场全由 `context.S` 用软件栈帧管理。
2. 由 V3F 统一配时钟和外设中断归属。只有 V3F 镜像（`Core_V3F`）调用 `SystemInit()`（配成 V5F 400 MHz、V3F 100 MHz、HCLK 100 MHz）和 `route_timers()`。两核共用 RCC 的 HB1 外设时钟寄存器，为避免启动时并发读改写冲突，在唤醒 V5F 前由 V3F 一次性打开两核用到的 TIM 时钟，并通过 `NVIC_SetAllocateIRQ()` 将各中断号分配给 `Core_ID_V3F` 或 `Core_ID_V5F`。示例和测量模式用到的 USART2、GPIOA、AFIO 时钟也在这里一并打开。
3. 两核各自调用 `SystemAndCoreClockUpdate()` 更新 `HCLKClock` 和 `SystemCoreClock`，供后面的 `wch_tick_init()` 计算定时器分频。示例模式下由 `WCH_CONSOLE_OWNER` 控制只有一个核初始化 USART2（PA2 发送，115200 8N1）：V3F 单核和 AMP 模式由 V3F 输出，V5F 单核模式由 V5F 输出，不抢串口。
4. 按运行模式决定是否唤醒 V5F 并启动内核：V3F 单核（`Run_Core == 0`）直接调 `tx_kernel_enter()`；V5F 单核（`Run_Core == 1`）由 V3F 执行 `fence iorw, iorw` 并调用 `NVIC_WakeUp_V5F(Core_V5F_StartAddr)` 唤醒 `0x00010000` 上的 V5F，随后 V3F 进入 `for (;;) wfi` 休眠，V5F 走完 `main()` 进入 `tx_kernel_enter()`；双核 AMP（`Run_Core == 2`）由 V3F 先调 `amp_init()` 初始化 IPC 和 `0x2017F000` 共享区，打内存屏障后再唤醒 V5F，之后两核各自调用 `tx_kernel_enter()`。

`tx_kernel_enter()` 正常情况下不返回，若意外返回会进入 `wch_panic(WCH_FAULT_KERNEL_EXIT)`（`0xE0`）停核保留现场。

## 四、接入 ThreadX 内核接口

调用 `tx_kernel_enter()` 后，ThreadX 会回调端口层的初始化和调度函数。[qingke/](../ports/threadx/qingke/README.md) 放共享代码。H417 的 V3F、V5F 都有 32 个通用寄存器，栈帧和切换汇编都用 [i/](../ports/threadx/qingke/i/README.md)。

### 1. 类型与临界区：`tx_port.h`

[tx_port.h](../ports/threadx/qingke/tx_port.h) 包含 [frame.h](../ports/threadx/qingke/i/frame.h) 在每个 C 和汇编文件编译时做 ABI 校验，再引入上游 `tx_port_riscv32_common.h` 复用 ThreadX 6.5.2 的标准数据类型、默认最小栈（`TX_MINIMUM_STACK = 1024`）、优先级数（`TX_MAX_PRIORITIES = 32`）和 `tx_user.h` 挂载点。

临界区默认开启 `WCH_INLINE_IRQ=ON`（定义 `TX_DISABLE_INLINE`）。`TX_DISABLE` 内联为 `csrrci %0, mstatus, 8`，原子关闭 `MIE` 并返回旧值。`TX_RESTORE` 内联恢复原 `MIE` 位，省去函数调用。关闭该选项则走上游 `tx_thread_interrupt_control.S` 的 `_tx_thread_interrupt_control()`。V5F 还有实验开关 `WCH_V5F_SINGLE_CSR_RESTORE`，可以把 `csrc + andi + csrs` 改为按保存位执行单条 `csrsi` 或 `csrci`。部分队列交接场景下 P99 略长，所以默认关闭。

### 2. 低级初始化：`_tx_initialize_low_level`（`dispatch.c`）

`tx_kernel_enter()` 最先调用 [dispatch.c](../ports/threadx/qingke/dispatch.c) 里的 `_tx_initialize_low_level()`：

```c
void _tx_initialize_low_level(void)
{
    __asm__ volatile("csrci mstatus, 8" ::: "memory");
    memset(irq_stack, 0xA5, sizeof(irq_stack));
    _tx_thread_system_stack_ptr = irq_stack + 1024;
    _tx_initialize_unused_memory = __tx_free_memory_start;
    ...
    idle_frame = initial_frame((uintptr_t)(idle_stack + 256), idle);
    wch_tick_init();
}
```

这里依次确保 `mstatus.MIE = 0`；准备好 16 字节对齐的 4 KiB 独立中断栈 `irq_stack[1024]` 并填满 `0xA5`（既供水位扫描，也在每次中断退出时由 `wch_irq_dispatch()` 检查栈底 `irq_stack[0] == 0xA5A5A5A5u`，损坏时以 `0xE1` 停机并保留栈底读回值）；把链接脚本划出的 `__tx_free_memory_start` 交给 `_tx_initialize_unused_memory`（即 `tx_application_define` 收到的 `first_unused_memory`）；在 1 KiB 独立空闲栈 `idle_stack[256]` 顶构造初始帧 `idle_frame`，指向 `idle()`（循环执行 `wfi`，开 `TX_NO_WFI=ON` 时执行 `nop`），无就绪线程时切到这里等中断，不占业务线程栈也不占中断栈；最后调用 `wch_tick_init()` 配好节拍定时器（此时 CPU 全局中断 `MIE` 仍关闭，不会提前触发）。

之后 ThreadX 初始化调度结构、创建系统定时器线程（栈大小在 [tx_user.h](../configs/dual/tx_user.h) 中设为 2048 B），再调用 `tx_application_define()`。`tx_application_define()` 运行在首个线程启动前，只用于创建对象和线程，不能阻塞等待。

### 3. 构造新线程首帧：`_tx_thread_stack_build`（`dispatch.c`）

每次调用 `tx_thread_create()`，ThreadX 会调用 `_tx_thread_stack_build(thread, entry)`（`entry` 是 ThreadX 内部的 `_tx_thread_shell_entry`）：

```c
static wch_frame *initial_frame(uintptr_t end, void (*entry)(void))
{
    wch_frame *f = (wch_frame *)((end & ~(uintptr_t)15) - WCH_FRAME_SIZE);
    memset(f, 0, sizeof(*f));
    f->x[0] = (uintptr_t)entry;
    f->x[2] = WCH_INITIAL_STATUS;
    __asm__ volatile("mv %0, gp" : "=r"(f->x[3]));
    __asm__ volatile("mv %0, tp" : "=r"(f->x[4]));
    return f;
}

void _tx_thread_stack_build(TX_THREAD *thread, void (*entry)(void))
{
    thread->tx_thread_stack_ptr = initial_frame((uintptr_t)thread->tx_thread_stack_end + 1, entry);
}
```

有两处细节容易出错：一是 `tx_thread_stack_end` 指向栈内存最后一个有效字节（闭区间末尾，如 2048 B 栈为 `base + 2047`），必须先加 1 变成开区间上界，再按 16 字节向下对齐并减去 `WCH_FRAME_SIZE`；二是首帧按“刚被中断打断的完整帧”来构造，`x[0]`（`mepc` 槽）放 `entry`，`x[2]`（`mstatus` 槽）放 `WCH_INITIAL_STATUS`（即 `WCH_BASE_STATUS | 0x80`，`MPIE=1`、`MIE=0`、`MPP=M`），`x[3]`/`x[4]` 继承当前 `gp`/`tp`，`call_frame` 由 `memset` 清零。这样新线程首次运行和老线程被抢占后恢复走同一条 `mret` 路径，执行 `mret` 时由硬件将 `MPIE` 搬到 `MIE` 打开全局中断并跳入 `entry`。

## 五、栈帧布局与上下文切换

本节介绍默认的 M 态路径。打开 `WCH_USER_MODE` 后，普通 M 线程仍沿用这条路径，U 线程多一块独立用户栈。中断和系统调用会在写栈前切到可信内核栈，详见 [M/U 移植教程](user-mode-porting.md#四用户线程是怎么第一次进-u-态的)。

相关代码位于 [frame.h](../ports/threadx/qingke/i/frame.h)、[context.S](../ports/threadx/qingke/i/context.S) 和 [dispatch.c](../ports/threadx/qingke/dispatch.c)。

### 为什么要分两种栈帧

线程让出 CPU 有两种触发路径，需要保护的寄存器数量不同：

- 异步中断抢占可能落在任意两条指令之间，被抢占线程的临时寄存器（`t0..t6`、`a0..a7`、单精度下的 `ft0..ft11`、`fa0..fa7`）可能正存着中间结果，必须保存全部寄存器，使用完整帧。
- 主动阻塞或让出（调用 `tx_queue_receive()`、`tx_semaphore_get()`、`tx_thread_sleep()` 或 `tx_thread_relinquish()`）经由普通 C 函数调用进入 `_tx_thread_system_return()`。按 [RISC-V ELF psABI 调用约定](https://riscv-non-isa.github.io/riscv-elf-psabi-doc/#_integer_register_convention)，调用方允许被调函数覆盖 `t*` 和 `a*`，只需保住 callee-saved 寄存器（`s0..s11`，浮点版外加 `fs0..fs11` 和 `fcsr`）、`gp`、`tp`、返回地址 `ra` 和进入前的中断状态。这就是默认开启的 `WCH_FAST_SWITCH=ON`。

**保存和恢复不是一一配对的。** 比如线程 A 调 `tx_queue_receive()` 没收到消息主动阻塞，栈顶是精简主动帧（`call_frame = 1`）；此时线程 B 被外设中断打断，栈顶是完整中断帧（`call_frame = 0`）；ISR 发消息唤醒了优先级更高的 A，中断退出时就要恢复 A 的主动帧。反过来，主动让出时也可能切到一个上次被中断打断的线程。

因此 `context.S` 的恢复入口 `.Lrestore` 只看即将恢复的目标帧里的 `call_frame` 标记：`0` 按完整帧弹出 `WCH_FRAME_SIZE` 字节，`1` 跳到 `.Lrestore_call` 只恢复主动切换保存的寄存器并弹出 `WCH_CALL_SIZE` 字节。由于线程栈内存会复用，上次主动切换留下的 `call_frame = 1` 可能正好落在下次中断帧的同一偏移上，所以 `wch_irq_entry` 每次建立完整中断帧都会显式执行 `sw zero, WCH_CALL_FRAME(sp)` 清零。

### 两种 ABI 下的栈帧布局

RISC-V 的 `x0` 恒为 0 不用存，`x2`（`sp`）出栈时靠加帧长还原也不用存，端口借 `x0` 槽存 `mepc`，借 `x2` 槽存 `mstatus`，保持 `x1..x31` 偏移规整。对照 [frame.h](../ports/threadx/qingke/i/frame.h)：

| 对比项 | 默认单精度浮点（`rv32imafc / ilp32f`） | 纯整数（`rv32imac / ilp32`） |
| --- | --- | --- |
| 复位 / 首帧 `mstatus` | `0x7800` / `0x7880` | `0x1800` / `0x1880` |
| 完整帧大小（首帧 / 空闲帧 / 中断帧） | 272 B | 144 B |
| 快速主动切换帧大小（`WCH_FAST_SWITCH=ON`） | 272 B（沿用同尺寸，只读写用到的槽） | 80 B（紧凑密排 `s0..s11`） |
| 关闭快速切换时的主动帧大小 | 272 B | 144 B |
| `call_frame` 标记字节偏移 | 268 | 0 |
| `mepc` / `mstatus` / `t0` 字节偏移 | 0 / 8 / 20 | 4 / 12 / 24 |

单精度浮点帧（272 字节，低地址到高地址，16 字节对齐）：

```text
偏移(字节)
  0  ┌────────────────────────────────────┐  <- WCH_EPC (mepc / 主动切换的 ra)
  4  │ x1 (ra)                            │
  8  │ x2 槽 -> WCH_STATUS (mstatus)      │
 12  │ x3 (gp), x4 (tp), x5 (t0 @20)...   │
 ... │ ... x31 (t6)                       │
128  ├────────────────────────────────────┤  <- WCH_FP
     │ f0 .. f31 (32 个单精度浮点寄存器)   │
256  ├────────────────────────────────────┤  <- WCH_FCSR (fcsr)
260  │ isr        (仅中断入口暂存 C 回调)  │  <- WCH_ISR
264  │ vector_time(仅测量版存硬件计数值)   │  <- WCH_VECTOR_TIME
268  │ call_frame (0=完整帧, 1=快速主动帧) │  <- WCH_CALL_FRAME
272  └────────────────────────────────────┘  <- 帧顶 (原 sp)
```

单精度开启 `WCH_FAST_SWITCH=ON` 时，主动切换只存取 `ra`（放 `WCH_EPC`）、`mstatus`、`gp`、`tp`、`t0`、`t1`（供计时探针使用）、`s0..s11`、`fs0..fs11`、`fcsr` 和 `call_frame = 1`，跳过其余 15 个整数和 20 个浮点临时寄存器。

纯整数帧（完整帧 144 字节 / 快速主动帧 80 字节）：

```text
完整中断帧 (144 B)                         快速主动切换帧 (80 B)
偏移                                       偏移
  0 ┌─────────────────────────┐              0 ┌─────────────────────────┐
    │ call_frame = 0          │                │ call_frame = 1          │
  4 │ x[0] -> mepc            │              4 │ WCH_EPC (ra)            │
  8 │ x1 (ra)                 │              8 │ (未用)                  │
 12 │ x[2] -> mstatus         │             12 │ WCH_STATUS (mstatus)    │
 16 │ x3 (gp)                 │             16 │ gp                      │
 20 │ x4 (tp)                 │             20 │ tp                      │
 24 │ x5 (t0) .. x31 (t6)     │             24 │ (仅 WCH_PROFILE 存 t0/t1)│
132 │ isr                     │             32 │ s0 .. s11 (连续密排 48B) │
136 │ vector_time             │             80 └─────────────────────────┘
140 │ reserved (对齐填充)      │
144 └─────────────────────────┘
```

纯整数模式下把 `call_frame` 挪到偏移 0，是因为两种帧长度不同（80 B 和 144 B），`.Lrestore` 拿到目标线程 `sp` 后必须先从 `0(sp)` 辨认类型，才能决定出栈多少字节。[dispatch.c](../ports/threadx/qingke/dispatch.c) 里用一组 `_Static_assert` 将 `sizeof(wch_frame)`、16 字节对齐和关键字段的 `offsetof` 与 [frame.h](../ports/threadx/qingke/i/frame.h) 中的宏绑定，错一个字节就会编译失败。

### 四条切换路径

1. 首次调度（`_tx_thread_schedule`）：`tx_kernel_enter()` 初始化完成后跳入这里。此时仍在启动栈，没有旧线程要保存。汇编先 `csrci mstatus, 8` 关中断，设 `a0 = 0`，把 `sp` 切到系统栈 `_tx_thread_system_stack_ptr` 并调用 `wch_dispatch(0)`。`select_thread(0)` 将 `_tx_thread_current_ptr` 设为 `_tx_thread_execute_ptr`，装载时间片，递增 `tx_thread_run_count` 并返回首帧指针，最后走 `.Lrestore` 执行 `mret` 启动首个线程。
2. 主动切换（`_tx_thread_system_return`）：线程阻塞、休眠或让出时由 ThreadX 调用。汇编先 `addi sp, sp, -WCH_CALL_SIZE` 留出栈帧，再执行 `csrrci t0, mstatus, 8` 关中断并读出原 `mstatus`。将 `ra` 存入 `WCH_EPC(sp)`，把原 `t0` 里的 `MIE`（bit 3）左移 4 位变成 `MPIE`（bit 7）与 `WCH_BASE_STATUS` 拼合写入 `WCH_STATUS(sp)`，使将来 `mret` 恢复进入前的中断状态。存完寄存器并置 `call_frame = 1`（开启快速切换时）后，将 `sp` 传入 `a0`，切到系统栈调用 `wch_dispatch(previous)`，保存旧线程栈指针和剩余时间片，取出下一线程帧走 `.Lrestore` 返回。
3. 中断进入与抢占（`WCH_THREADX_IRQ` -> `wch_irq_entry` -> `wch_irq_dispatch`）：外设中断触发后，PFIC 按向量表跳入 `WCH_THREADX_IRQ` 生成的入口：关中断、在当前栈减 `WCH_FRAME_SIZE`、保存 `t0` 并用 `t0` 传入 C 回调地址，跳至 `wch_irq_entry`。公共入口把回调地址暂存到 `WCH_ISR(sp)`，清零 `WCH_CALL_FRAME(sp)`，保存 `mstatus`、`mepc` 和全套寄存器；若 `_tx_thread_system_state == 0`（最外层中断），把 `sp` 切到 4 KiB 系统栈，调用 `wch_irq_dispatch(frame, isr)`。`wch_irq_dispatch()` 递增 `_tx_thread_system_state`，最外层且有运行线程时先将 `frame` 写回 `_tx_thread_current_ptr->tx_thread_stack_ptr` 供回调或分析钩子读取，随后调用 `isr()`。回调返回后兜底关中断，递减 `_tx_thread_system_state`，核对 `irq_stack[0] == 0xA5A5A5A5u`。若仍在中断嵌套中、`_tx_thread_preempt_disable != 0` 或 `_tx_thread_current_ptr == _tx_thread_execute_ptr`，直接返回原 `frame`；否则递增 `wch_irq_preemptions` 并调 `select_thread(frame)` 切换线程。
4. 空闲态：没有就绪线程时 `_tx_thread_execute_ptr` 为 `NULL`，`select_thread()` 将 `_tx_thread_current_ptr` 置空、时间片清零并返回 `idle_frame`，CPU 在 `idle_stack` 上执行 `wfi`。后续中断唤醒线程时，中断入口把 `idle()` 被打断的现场存回 `idle_frame`，出口返回被唤醒线程的栈帧。

### 线程栈的双帧叠加预算

看 `context.S` 里 `_tx_thread_system_return` 的开头几条指令：

```asm
    addi sp, sp, -WCH_CALL_SIZE
    sw t0, WCH_T0(sp)           /* 浮点模式或测量版 */
    csrrci t0, mstatus, 8       /* 执行完这一条才真正关中断 */
```

在减完 `sp`、尚未执行到 `csrrci` 关中断的窗口里，如果恰好来了一个外设中断，中断入口会在当前 `sp` 下方再压入一个完整中断帧 `WCH_FRAME_SIZE`。因此每个线程栈仅给上下文切换兜底就要预留：

- 默认单精度浮点版：`272 + 272 = 544 B`
- 纯整数快速切换（`WCH_INTEGER_ONLY=ON, WCH_FAST_SWITCH=ON`）：`80 + 144 = 224 B`
- 纯整数完整切换（`WCH_INTEGER_ONLY=ON, WCH_FAST_SWITCH=OFF`）：`144 + 144 = 288 B`

在这之上再叠加业务函数调用深度、局部变量和 ThreadX API 栈开销。仓库示例给业务线程和定时器线程各分了 2 KiB（端口默认最小限制 `TX_MINIMUM_STACK` 为 1024 B）。所有线程栈数组都要加 `_Alignas(16)` 满足 16 字节对齐。

`TX_ENABLE_STACK_CHECKING` 开启 ThreadX 的栈检查，应用负责注册出错时的处理函数。普通示例在 `tx_application_define()` 开头调用 [example_init()](../examples/example.h)，检查注册结果并在发现线程栈错误时保留线程地址。中断栈仍由 `wch_irq_dispatch()` 在中断退出时检查，故障码见[调试排错](#九调试排错与常见故障码)。

## 六、系统节拍（Tick）与外设中断接入

### 1. 系统节拍：默认使用 SysTick0 / SysTick1，支持切回 TIM2～TIM7

[soc/dual/tick.c](../soc/dual/tick.c) 默认使用芯片自带的 `SysTick0`（V3F，`SysTick0_IRQn = 12`）和 `SysTick1`（V5F，`SysTick1_IRQn = 13`）作为 1 kHz 系统节拍，将全部硬件 TIM 释放给应用业务：

- **禁止调用原厂 SDK 延时函数**：使用 SysTick 作为 RTOS 时基时，严禁在内核启动后调用原厂 `debug.c` 里的 `Delay_Init` / `Delay_Us` / `Delay_Ms`，这些函数会改写 `SysTick0` / `SysTick1` 的控制与比较寄存器并关闭计数，导致 RTOS 节拍停振或异常；任务内延时请改用 `tx_thread_sleep()`。
- **双核共享状态寄存器原子清除**：CH32H417 的 `SysTick0->ISR`（`0xE000F004`）由两核共享（bit 0 为 SysTick0，bit 1 为 SysTick1，均为 RW0 写 0 清零、写 1 无效）。驱动不采用存在跨核竞态的 `ISR &= ~bit`，而是由 V3F 直接写 `(1u << 1)`、V5F 直接写 `(1u << 0)`，单次写操作原子清除本核标志且绝不误清对端标志。
- **切回硬件 TIM**：如果应用必须使用原厂 `Delay_*` 延时函数，或启用了占用 SysTick 作自由周期计数器的性能计时开关（`WCH_PROFILE` / `WCH_ECALL_TIMING`），可改 [configs/dual/wch_timers.h](../configs/dual/wch_timers.h) 或在 CMake 传 `-DWCH_V3F_TIM=6 -DWCH_V5F_TIM=7`（可选 TIM2～TIM7，两核不能重复），[timer_select.h](../soc/dual/timer_select.h) 和 CMake 会自动校验冲突并切换对应的时钟、IRQ 号和向量名。

SysTick 模式下，`wch_tick_init()` 检查 `HCLKClock` 能被 `TX_TIMER_TICKS_PER_SECOND`（1000）整除后设置 `CMP = HCLKClock / 1000 - 1`、`CTLR = 0x0F`（自动重装 + HCLK + 开中断 + 使能）并打开对应 SysTick 与 `Software_IRQn` 中断（优先级 `0xE0`）。切到硬件 TIM 模式时，则先分频出 1 MHz 基准（`PSC = HCLKClock / 1000000 - 1`）和 1 ms 重装值（`ATRLR = 1000 - 1`），不满足整除或位宽条件则调 `wch_panic(0x10)`。

节拍中断经 [vectors.S](../soc/dual/vectors.S) 进 `wch_tick_isr()`，先清本核时基到期标志、递增不受 `tx_time_set()` 影响的硬件单调计数 `wch_ticks`（供 AMP 超时判断使用），再调上游 `_tx_timer_interrupt()` 推进系统时钟、软件定时器和时间片。开启选项 `-DWCH_COMPACT_TICK=ON` 时，不链接上游 `tx_timer_interrupt.S`，改走 `tick.c` 内联的 `advance_tick()`，省一次汇编跳转。

### 2. 给自己的应用接入外设中断

所有中断都必须经过 `wch_irq_entry` 保存完整现场、切系统栈并在退出时触发调度，不能在 C 文件里写原厂那种 `__attribute__((interrupt("WCH-Interrupt-fast"))) void XXX_IRQHandler(void)`。那样编译器会按硬件压栈或直接 `mret` 生成代码，在中断里调用 `tx_queue_send` 唤醒高优先级线程时无法正常切换。

下面用 `TIM2` 说明接入外设中断的四个步骤。

1. 在 `third_party/CH32H417EVT-1.81/EVT/EXAM/SRC/Startup/startup_ch32h417_v3f.S`（或 `v5f.S`）的 `_vector_base` 里查准向量名，如 `TIM2_IRQHandler` 或 `USART2_IRQHandler`。
2. 新建或编辑一个大写 `.S` 汇编文件（以便运行 C 预处理器），加入构建目标，用 [ports/threadx/qingke/wch_irq.h](../ports/threadx/qingke/wch_irq.h) 里的 `WCH_THREADX_IRQ` 宏生成强符号覆盖弱定义（注意同一个向量不能重复绑定，也不要和节拍或测试定时器冲突）：

```asm
#include "wch_irq.h"
    WCH_THREADX_IRQ TIM2_IRQHandler, my_timer_isr
```

3. 在 V3F 启动阶段打开外设时钟并调用 `NVIC_SetAllocateIRQ(TIM2_IRQn, Core_ID_V3F)`（或 `Core_ID_V5F`）分配所属核；在目标核上先建好线程和队列/信号量，再清挂起标志、设优先级、开外设和 PFIC 中断使能。
4. 编写普通 C 回调函数：

```c
void my_timer_isr(void)
{
    if (TIM2->INTFR & TIM_UIF)
    {
        TIM2->INTFR = (uint16_t)~TIM_UIF;                 /* 先清硬件中断源 */
        ULONG msg = 1;
        (void)tx_queue_send(&my_queue, &msg, TX_NO_WAIT); /* 只用非阻塞调用，注意处理队列满 */
    }
}
```

写回调要守住四条：函数签名必须是普通 `void xxx(void)`，不加 `interrupt` 或 `naked` 属性；进回调先清外设中断标志避免重入；只能调允许在 ISR 中使用的 ThreadX 服务，等待参数必须传 `TX_NO_WAIT` 并处理队列满等返回值；耗时工作交给线程处理，不在回调里手动开嵌套或写 `mret`。

## 七、双核镜像拼接与 AMP 通信

### 1. 五个 ELF 与两个组合 BIN

CMake 一次生成 5 个 ELF，对应三种运行模式。[tools/check.py](../tools/check.py) 加载 [H417 校验规则](../tools/dual/image.py)，核对各 ELF 的入口地址、向量表、ABI、内存边界和版本串，再按偏移拼出双核整包 BIN。中间间隙填 `0xFF`。

| 运行模式 | Flash 偏移 `0x00000` | Flash 偏移 `0x10000` | 实际烧录文件 | 说明 |
| --- | --- | --- | --- | --- |
| V3F 单核 | `v3f.bin` | 不用 | `v3f.bin` | 只跑 V3F，不唤醒 V5F |
| V5F 单核 | `v5f_boot.bin` | `v5f.bin` | `v5f_pair.bin` | V3F 配时钟、唤醒 V5F 后 `wfi`，ThreadX 跑在 V5F |
| 双核 AMP | `amp_v3f.bin` | `amp_v5f.bin` | `amp_pair.bin` | 两核各跑一套 ThreadX，通过 IPC + HSEM 通信 |

不要单独把 `v5f.bin` 烧到偏移 `0`。CH32H417 上电只从偏移 `0` 启动 V3F，没有 `v5f_boot.bin` 做引导，V5F 不会启动。

### 2. 双核 AMP 各自独立

AMP 模式下，V3F 和 V5F 各自链接一份完整的 ThreadX 静态库，拥有独立的 RAM、节拍定时器、线程表、就绪队列和内核对象。即使像 [examples/dual/amp.c](../examples/dual/amp.c) 或 [examples/dual/user_amp.c](../examples/dual/user_amp.c) 那样编译同一份源码，两核里的线程与内核对象地址不同、数据隔离。一个核不能操作另一个核的 `TX_QUEUE *` 或 `TX_SEMAPHORE *`，也不支持跨核迁移线程。

### 3. 核间通信实现（`soc/dual/amp.c`）

[amp.c](../soc/dual/amp.c) 组合了三个硬件资源实现握手通道：

- 共享 RAM（`0x2017F000`，4 KiB）存放 `amp_shared` 结构体，记录魔数 `AMP_MAGIC`（`0x414D5031`，即 ASCII `"AMP1"`）、两核发送计数 `counts[2]`、累计总数 `total` 和校验载荷 `payload[2]`。
- 硬件信号量 `HSEM_ID1`（`HSEM_FastTake` / `HSEM_ReleaseOneSem`）给共享区加互斥锁，拿不到锁不死等，直接返回等下一轮。
- 核间通信 `IPC` 使用通道 0（V3F 发到 V5F，写 `MSG[0]`）和通道 1（V5F 回 V3F，写 `MSG[1]`）。在拿锁后、写 IPC 前、放锁前都插 `fence iorw, iorw` 内存屏障，保证共享内存和外设写操作按序对另一核可见。

协议采用单在途（in-flight = 1）问答：唤醒 V5F 前由 V3F 调 `amp_init()` 清零共享区、初始化 IPC 并写 `SHARED->magic = AMP_MAGIC`。运行后两端定期调 `amp_poll()`：V3F 在 `sent == received` 时发下一个递增序号 `sent`，把 `sent ^ AMP_MAGIC` 写入 `payload[0]`、递增 `counts[0]` 和 `total` 后写 `IPC_MSG[0]`；V5F 读到 `IPC_MSG[0]` 变化后校验 `magic`、`total == counts[0] + counts[1]`、序号正好加 1 及 `payload[0] == message ^ AMP_MAGIC`，全部通过后把相同序号回写到 `IPC_MSG[1]`。

`amp_poll()` 用本核的单调计数 `wch_ticks` 计算距上次收到对端新序号的时间。超过 5 秒无进展时以 `0xA1` 停机，并在 `wch_fault_detail` 中保留最近收到的序号。共享区校验错误报 `0xA2`，序号跳变或载荷不符报 `0xA3`。

两核都要定期调用 `amp_poll()`。纯 M 态的 [amp.c](../examples/dual/amp.c) 每 10 ms 轮询一次。混合态的 [user_amp.c](../examples/dual/user_amp.c) 在收到消息和队列等待超时时都会轮询，避免用户线程停止后对核也超时。改写应用时，保留[有时限的队列等待](../examples/dual/README.md#计数停止时的-amp-握手)，或用独立 M 线程维护握手。

## 八、纯整数模式与常用构建开关

### 什么时候切到纯整数模式（`WCH_INTEGER_ONLY=ON`）

确认应用、中断回调、外设驱动和链接库都不用硬件浮点后，可以开启 `WCH_INTEGER_ONLY=ON`。完整帧从 272 B 缩到 144 B，快速主动帧从 272 B 缩到 80 B。建议用独立目录构建，并在实际负载下核对耗时。

```powershell
cmake --preset dual-release -B build/examples/integer -DWCH_INTEGER_ONLY=ON
cmake --build build/examples/integer
python tools/check.py build/examples/integer
```

不要手工只改 `-mabi=ilp32` 而保留 `-march=rv32imafc`，那样编译器仍可能生成硬件浮点指令，启动关闭 `mstatus.FS` 后执行到浮点指令会立即进 `HardFault`。端口代码直接依据编译器内置宏 `__riscv_flen` 与 `__riscv_float_abi_soft` / `__riscv_float_abi_single` 自动切换整数与单精度上下文（无需外部手工定义 `WCH_INTEGER_ONLY` 宏）；CMake 开关 `WCH_INTEGER_ONLY=ON` 会同步切换编译、链接选项和启动 `mstatus`（`0x1800`），[frame.h](../ports/threadx/qingke/i/frame.h) 在编译期、[check.py](../tools/check.py) 检查 `.riscv.attributes` 时也会做双重校验。切回浮点模式时同样要全量重编。

### 常用 CMake 开关速查

| 开关 | 默认值 | 用途 |
| --- | --- | --- |
| `WCH_INTEGER_ONLY` | `OFF` | 切到 `rv32imac / ilp32` 纯整数模式，关闭 FPU 与浮点上下文 |
| `WCH_USER_MODE` | `OFF` | 启用 M/U 线程、独立内核栈和 ECALL 分发 |
| `WCH_PMP` | `OFF` | 需配合 `WCH_USER_MODE`，限制 U 态代码和数据的访问范围 |
| `WCH_FAST_ECALL` | `ON` | 仅影响来自 U 态的同步 ECALL，允许抢占保存和恢复临时寄存器的阶段 |
| `WCH_FAST_SWITCH` | `ON` | 主动切换按 ABI 只保存 callee-saved 寄存器；关闭后主动切换也存完整帧 |
| `WCH_INLINE_IRQ` | `ON` | 内联临界区（`TX_DISABLE_INLINE`）；关闭后走 `_tx_thread_interrupt_control` 函数 |
| `WCH_V5F_SINGLE_CSR_RESTORE` | `OFF` | 实验开关，V5F 临界区退出时只做单条 `csrsi`/`csrci` 恢复，默认关闭 |
| `WCH_COMPACT_TICK` | `OFF` | 用 `tick.c` 中的合并版 `advance_tick()` 代替上游 `tx_timer_interrupt.S` |
| `TX_NO_WFI` | `OFF` | 空闲线程不执行 `wfi`，改为开中断 `nop` 轮询 |
| `TX_ENABLE_EXECUTION_CHANGE_NOTIFY` | `OFF` | 打开 ThreadX 执行通知钩子（`_tx_execution_*`），供分析工具统计各线程和 ISR 耗时 |
| `WCH_V3F_TIM` / `WCH_V5F_TIM` | `auto`（默认 `systick`） | 覆盖 [wch_timers.h](../configs/dual/wch_timers.h) 的时基配置，可选 `systick`（`255`，禁止调用 SDK `Delay_*`）或 `2`～`7`（两核不可共用同一 TIM） |
| `WCH_LIBC_HEAP_SIZE` | `4096` | 每核给 EVT `_sbrk` 预留的 C 库堆字节数，16 字节对齐，之后为 ThreadX 空闲内存 |

测试和性能诊断开关（`WCH_SMOKE_TESTS`、`WCH_API_TESTS`、`WCH_PROFILE`、`WCH_UPSTREAM_TESTS` 等）需要本地测试套件。

## 九、调试排错与常见故障码

板子卡住时，用 GDB 或 OpenOCD 停核查看 [boot.c](../boards/dual/boot.c) 里的 `wch_fault`、`wch_fault_caller`（调用方返回地址，可用 `addr2line` 反查源码行号）和 `wch_fault_detail`（附加状态值）。`wch_panic()` / `wch_panic_detail()` 关掉中断、记录现场并调用可选弱符号钩子 `wch_panic_hook()`，随后停机。所有公共故障码统一定义在 [wch_fault.h](../ports/threadx/qingke/wch_fault.h)。混合态下如果只是一个 U 线程停止，先查本核的 [wch_user_fault](user-mode.md#用户线程停止时查哪里)。

```c
volatile struct {
    unsigned code;   /* 故障码 */
    uint32_t pc;     /* 当时的 mepc */
    uint32_t cause;  /* 当时的 mcause */
    uint32_t status; /* 当时的 mstatus */
} wch_fault;
extern volatile uint32_t wch_fault_caller; /* 软件 panic 的调用点地址 (ra) */
extern volatile uint32_t wch_fault_detail; /* 附加诊断值（如 ThreadX status） */
```

下表列出板级启动、端口和普通示例的统一故障码。运行测试固件时，回归断言和计时探针故障码另见本地 `tests/dual/README.md`。

| 故障码 | 宏名（`wch_fault.h`） | 来源文件 | 含义 |
| --- | --- | --- | --- |
| `0x10` | `WCH_FAULT_CLOCK` | `soc/*/tick.c` | 时钟频率回读不符，或算不出合法的 1 MHz 分频 / 16 位重装值（`detail` 为时钟值） |
| `0x11` | `WCH_FAULT_CONSOLE` | `boards/dual/boot.c` | 串口发送轮询 `TXE` 超时（检查引脚、时钟或是否抢串口） |
| `0x20` | `WCH_FAULT_APP_API` | `examples/example.h` | 栈错误通知注册失败，或其他 M 态 API 返回非预期状态。`wch_fault_detail` 保存原始返回值 |
| `0xA1` | `WCH_FAULT_AMP_TIMEOUT` | `soc/dual/amp.c` | 双核 AMP 对端超过 5 秒无新应答（检查对端是否启动、是否高频调 `amp_poll`） |
| `0xA2` | `WCH_FAULT_AMP_HEADER` | `soc/dual/amp.c` | 共享区 `0x2017F000` 的魔数不对，或 `total != counts[0] + counts[1]` |
| `0xA3` | `WCH_FAULT_AMP_SEQ` | `soc/dual/amp.c` | IPC 收到的序号不是递增 +1，或 `payload` 异或校验失败 |
| `0xE0` | `WCH_FAULT_KERNEL_EXIT` | `boards/*/boot.c` | `tx_kernel_enter()` 意外返回 |
| `0xE1` | `WCH_FAULT_IRQ_STACK` | `ports/threadx/qingke/dispatch.c` | 中断系统栈底部的 `0xA5A5A5A5` 哨兵被改写，说明 ISR 栈溢出 |
| `0xE2` | `WCH_FAULT_USER_CSR` | `soc/dual/user_memory.c`、`soc/single/user_mode.c` | U 态中断权限或软件压栈锁定配置读回不一致（`detail` 为读回 CSR 值） |
| `0xE3` | `WCH_FAULT_PMP` | `soc/dual/user_memory.c`、`soc/single/pmp.c` | PMP 地址或策略读回不一致，停止启动（`detail` 为读回 `pmpcfg0`） |
| `0xE4` | `WCH_FAULT_USER_TERM` | `ports/threadx/qingke/i/user.c` | 终止出错的当前线程后意外返回 |
| `0xE6` | `WCH_FAULT_THREAD_STACK` | `examples/example.h` | ThreadX 检测到线程栈异常。`wch_fault_detail` 保存出错的 `TX_THREAD` 地址，混合态下检查的是内核栈 |
| `0xEF` | `WCH_FAULT_HARDFAULT_M` | `soc/single/fault.S` | 单核纯 M 态 NMI / HardFault，现场在 `wch_fault_mepc` 与 `wch_fault_mcause` |
| `0xF0` | `WCH_FAULT_HARDFAULT` | `boot.c` 或 `context.S` | 双核纯 M 下的 HardFault，或混合态下的 NMI、M 态 ECALL 和不可恢复的 M 态异常 |

## 十、移植到其他沁恒 RISC-V 芯片时的核对项

CH32V307、CH592、CH583 等型号已使用[单核启动和节拍配置](single.md)。再接入同类芯片时先核对下面五点。各系列的验收顺序见[适配计划](../ROADMAP.md)。

1. 核对指令集、寄存器数和 ABI。32 个通用寄存器的内核选 [qingke/i/](../ports/threadx/qingke/i/README.md)，CH32V003 等 RV32E 型号选 [qingke/e/](../ports/threadx/qingke/e/README.md)。两者共用 [qingke/](../ports/threadx/qingke/README.md) 下的调度和中断绑定。
2. 核对原厂启动汇编的 `mstatus`，进入 `main` 时保持 M 态并关闭 `MPIE`/`MIE`。在支持 `INTSYSCR` 的内核上关闭硬件压栈和嵌套，V3A 不写 `0x804`。确认 `mtvec` 模式和向量名与 `WCH_THREADX_IRQ` 一致。
3. 核对链接脚本的堆、栈和空闲内存。查看原厂 `_sbrk` 用到的符号（通常是 `_end`、`_heap_end`），按本文第二节分开 C 库堆和 `__tx_free_memory_start .. __tx_free_memory_end`，确认栈 16 字节对齐。
4. 选一个空闲定时器配出 1 kHz 更新中断，用 `WCH_THREADX_IRQ` 绑定 `wch_tick_isr()`。确认中断源后调用上游节拍入口或 [C 版入口](../ports/threadx/qingke/compact_tick.h)。
5. 编好后先跑 `check.py` 检查向量、ABI 和内存边界，再跑 Unicorn 仿真和 ThreadX 官方回归用例，最后上板做多轮冷启动复位和长时间运行测试。
