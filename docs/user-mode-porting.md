<!-- SPDX-License-Identifier: Apache-2.0
     @file user-mode-porting.md
     @brief 以 CH32H417 的计数线程为例，说明从纯 M 态接入 U 态、双栈、ECALL、PMP 和中断抢占的过程。 -->

# 在 CH32H417 上给 ThreadX 加 U 态

默认配置下，ThreadX 和所有应用线程都跑在 M 态（机器态）。开启混合运行后，内核、外设驱动、中断处理、串口输出和双核通信留在 M 态。业务线程可以按需切到 U 态（用户态）。开启 PMP 后，硬件才会限制 U 态的访存范围。需要等待信号量、发队列或休眠时，用户线程通过 `ecall` 进入 M 态，内核处理完再用 `mret` 返回。

实际示例用 `wch_u_sleep()` 让计数线程周期休眠。休眠结束后，CPU 先在 M 态完成 ThreadX 调用，再切回 U 态执行 `ecall` 后面的指令。下文还用一个信号量教学片段演示如何等待外部事件。

整套机制建立在三个基础上：计数线程从头到尾只有一个 `TX_THREAD` 控制块，优先级、时间片和阻塞链表全部沿用 ThreadX 原有实现，没有另建代理线程；每个用户线程配两块独立的栈，用户栈放业务代码自己的局部变量，内核栈供 ThreadX 调度、系统调用和保存用户寄存器现场使用，哪怕用户栈指针损坏，异常入口也能通过 `mscratch` 找回内核栈；U 态拿不到 `&messages` 这类内核对象指针，只传静态授权表的下标，由 M 态查表校验后再调用内核接口。

下文以双核 M/U 混合态示例（[examples/dual/user_mode.c](../examples/dual/user_mode.c) 与 [examples/dual/user_amp.c](../examples/dual/user_amp.c)）为例展开。目标板是 CH32H417QEU6，依赖 [CH32H417EVT-1.81](https://www.wch.cn/downloads/CH32H417EVT_ZIP.html) 和 [ThreadX v6.5.2.202603b_rel](https://github.com/eclipse-threadx/threadx/tree/v6.5.2.202603b_rel)。纯 M 态的移植过程见[基础移植说明](porting.md)。

- 改动应用代码，先看[跑通计数器示例](#一先跑通计数器示例)和[把现成线程改到 U 态](#二把一个现成的线程改到-u-态)。
- 修改端口底层，按顺序看[启动与 PMP 隔离](#三启动改造内存布局与-pmp-隔离)、[第一次进 U 态](#四用户线程是怎么第一次进-u-态的)、[阻塞与两次 mret](#五等一次信号量为什么要两次-mret)、[队列传参拷贝](#六发队列时为什么要多拷贝一次)。
- 接外设中断、排查故障或上板，直接看[中断与故障排查](#七外设中断怎么接线程不动了怎么查)、[单步跟踪与上板验证](#八自己单步跟一遍再上板验证)。
- 移植到其他青稞 MCU，看[最后一节](#九换到另一颗青稞-mcu哪些地方要重做)。

## 一、先跑通计数器示例

默认 `dual-user` 预设中，计数线程在 U 态运行，打印线程、串口驱动和 ThreadX 内核在 M 态运行。每核的 `tx_application_define()` 先通过 [example_init()](../examples/example.h) 注册线程栈错误通知，再创建队列和线程。

| 镜像 | U 态 `count_samples()` | M 态 `print_count()` |
| --- | --- | --- |
| `v3f`、`v5f` | 每次休眠 1000 拍，递增并发送计数 | 收到消息后打印 `count` |
| `amp_v3f`、`amp_v5f` | 每次休眠 10 拍，递增并发送序号 | 收到消息后推进握手，每满 100 条输出 `count` 和 `peer`。等队列 1 秒超时后仍推进握手 |

两种镜像都只授权 `SEND_COUNT = 0` 用于发送队列消息。默认节拍为 1 kHz。第二节的 `pulse` 信号量和定时器回调仅用于讲解另一种唤醒方式。

先按[根目录说明](../README.md#先跑起来)准备好工具链和依赖。下面的构建命令都在仓库根目录的 PowerShell 中执行，不需要连接开发板。要查参数和返回码，可以直接看 [M/U 接口速查](user-mode.md)。

```powershell
cmake --preset dual-user -DWCH_FAST_ECALL=ON -DWCH_INTEGER_ONLY=OFF
cmake --build --preset dual-user --parallel 4
python tools/check.py build/examples/dual-user
```

镜像检查通过后，可以[上板看串口](#2-在板上看计数器输出)。

与混合态相关的几个 CMake 选项分工如下：

| CMake 开关 | 默认值 | 作用 |
| --- | --- | --- |
| `WCH_USER_MODE` | `OFF` | 启用 M/U 混合态，编入用户线程、双栈切换、ECALL 和用户故障处理 |
| `WCH_PMP` | `OFF` | 启用硬件内存保护，限制 U 态可访问的地址范围（需先开 `WCH_USER_MODE`） |
| `WCH_FAST_ECALL` | `ON` | 仅在混合态生效，缩短同步系统调用的关中断时间；关闭后改为每次保存和恢复全部寄存器 |
| `WCH_FAST_SWITCH` | `ON` | 控制线程主动交出 CPU 时的现场精简，与 `WCH_FAST_ECALL` 互不冲突 |

`dual-user` 预设默认打开 `WCH_USER_MODE` 和 `WCH_PMP`，纯 M 态的 `dual-release` 默认都关。只开 `WCH_USER_MODE`、关闭 `WCH_PMP` 可以单独调试换栈，但硬件不会拦截 U 态改写内核内存。

调试汇编时，可以另外编一份关闭快速 ECALL 的完整现场版本留作对照：

```powershell
cmake --preset dual-user -B build/examples/mu-guide-full -DWCH_FAST_ECALL=OFF
cmake --build build/examples/mu-guide-full --parallel 4
python tools/check.py build/examples/mu-guide-full
```

CMake 会缓存上次传入的 `-D` 选项，不同配置建议用 `-B` 放进不同目录。改动开关后要重新配置、编译并运行 `check.py`；不要只在示例 `.c` 里手写 `#define WCH_USER_MODE`，那样汇编和链接脚本都不会同步切换。

## 二、把一个现成的线程改到 U 态

### 1. 划分 M 态和 U 态的数据

本节沿用拆分前的信号量教学片段。M 态的定时器回调 `on_timer()` 每 10 ms 释放一次信号量 `pulse`。计数线程要等 `pulse`，然后往 `messages` 队列发消息，因此需要两项授权。当前可构建示例用休眠代替等待信号量，无需 `WAIT_PULSE`。

| 位置 | 计数器示例中的对象 | 原因 |
| --- | --- | --- |
| M 态内存 | `TX_THREAD producer`、`producer_stack`、配置 `counter`、授权表 `grants` | 调度、现场恢复和权限检查依赖它们，不能允许 U 态修改 |
| M 态内存 | `pulse`、`messages`、队列存储 `storage`、`print_count()` | 内核对象归 M 态操作，打印线程负责串口输出和双核 AMP 握手 |
| U 代码区 | `count_samples()`、它调用的用户函数、用户侧只读常量 | 开 PMP 后，普通内核代码和只读常量不对 U 态开放 |
| U 数据区 | `user_stack`、栈上局部变量 `count`、用户侧无初值变量 | 用户代码自行读写，传给系统调用的缓冲区（如 `&count`）也要放在这里 |

### 2. 把对象指针换成授权表下标

可对照双核的 [queue.c](../examples/dual/queue.c) 与 [user_mode.c](../examples/dual/user_mode.c)，或单核的 [queue.c](../examples/single/queue.c) 与 [user_mode.c](../examples/single/user_mode.c)。下面这段纯 M 线程额外等待信号量。

```c
static void count_samples(ULONG unused)
{
    (void)unused;
    ULONG count = 0;
    for (;;)
    {
        example_check(tx_semaphore_get(&pulse, TX_WAIT_FOREVER));
        ++count;
        example_check(tx_queue_send(&messages, &count, TX_WAIT_FOREVER));
    }
}
```

改到 U 态后，需要补上授权表 `grants`、用户栈 `user_stack` 和配置结构体 `counter`。下面按 [wch_user.h](../ports/threadx/qingke/i/wch_user.h) 的字段名初始化。`SEND_COUNT` 在这张两项授权表中是 1，移植时应使用各自配置里的枚举名。

```c
/** @brief 句柄编号只在当前线程的授权表内有效。 */
enum
{
    WAIT_PULSE, /* 0 号 */
    SEND_COUNT  /* 1 号 */
};

/* M 态静态授权表：每项绑定一项具体操作和一个内核对象 */
static const wch_user_grant grants[] = {
    [WAIT_PULSE] = {WCH_U_SEMAPHORE_GET, &pulse},
    [SEND_COUNT] = {WCH_U_QUEUE_SEND, &messages},
};

/* 供 U 态业务代码使用的用户栈，WCH_USER_DATA 会将其放入用户数据区并 16 字节对齐 */
static WCH_USER_DATA UCHAR user_stack[2048];

/** @brief 放入用户代码区。出错直接 return，打印线程会发现消息中断。 */
static WCH_USER_CODE void count_samples(ULONG count)
{
    while (wch_u_semaphore_get(WAIT_PULSE, TX_WAIT_FOREVER) == TX_SUCCESS)
    {
        ++count;
        if (wch_u_queue_send(SEND_COUNT, &count, TX_WAIT_FOREVER) != TX_SUCCESS)
            return;
    }
}

/* 保存在 M 态的只读配置 */
static const wch_user_config counter = {
    .entry = count_samples,
    .input = 0,
    .stack = user_stack,
    .stack_size = sizeof(user_stack),
    .grants = grants,
    .grant_count = sizeof(grants) / sizeof(grants[0]),
};
```

在 `tx_application_define()` 中先调用 `example_init()`，再创建 `pulse` 和 `messages`。把原来创建 `producer` 的 `tx_thread_create()` 换成下面的调用，M 态的 `example_check()` 会检查返回状态。

```c
example_check(wch_user_thread_create(&producer, "counter", &counter,
                                     producer_stack, sizeof(producer_stack),
                                     10, 10, TX_NO_TIME_SLICE, TX_AUTO_START));
```

### 3. 改完后重点核对五处

- 不要传反或共用两块栈。`counter.stack`（`user_stack`）给 U 态代码用，`wch_user_thread_create()` 参数里的 `producer_stack` 给 ThreadX 内核和系统调用用（原来的线程栈可以直接当内核栈）。每个用户线程必须独占自己的两块栈。
- 配置、授权表和内核对象要声明为静态或全局变量，不能放在 `tx_application_define()` 的局部栈上，否则函数返回后会被覆盖。
- 句柄按“线程 + 动作”绑定。`WAIT_PULSE` 的下标是 0，但授权表第 0 项只允许 `WCH_U_SEMAPHORE_GET`。如果代码里误调 `wch_u_semaphore_put(WAIT_PULSE)`，M 态会拒绝并返回 `TX_CALLER_ERROR`（`0x13`）。既要取又要放，需要单独加一项 `WCH_U_SEMAPHORE_PUT`。不同线程的 0 号句柄彼此无关。
- 分区宏要加全，U 态也不要直接调用 M 态函数。用户函数加 `WCH_USER_CODE`（进 `.wch_user.text`），显式只读表加 `WCH_USER_CONST`（进 `.wch_user.rodata`），用户栈和无初值变量加 `WCH_USER_DATA`（进 `.wch_user.bss`，上电清零，带非零初值的数据改由 M 态在线程启动前写入）。U 态不能直接调 `printf`、`wch_log`、普通 `tx_*` 或外设驱动，要打印就发队列给 M 线程。另外要留意编译器自动引入的辅助函数和只读表，比如 64 位除法、大结构体拷贝调用的 `memcpy` 或 `switch` 跳转表，它们可能落在内核区；关 PMP 正常、开 PMP 报取指或读异常时，反汇编故障地址就能确认。
- 队列消息长度要两头一致。示例建队时用的是 `TX_1_ULONG`（每条 1 个字，共 4 字节），所以传 `&count` 没问题，`storage[4]` 表示最多存 4 条。如果改成每条 2 个字，收发两端都必须传 `ULONG msg[2]`。端口能检查地址是否越出用户数据区，但不知道 C 代码里只定义了一个单字变量。

## 三、启动改造、内存布局与 PMP 隔离

从纯 M 工程开始改时，先确认原有的 M 态线程和系统节拍都能正常工作，再接入下面这几部分。ThreadX 原有的就绪表、等待链表和时间片逻辑不需要改动。

### 1. 源文件和宏定义

参照[青稞端口](../cmake/ports/qingke.cmake)和 [dual_image()](../cmake/dual/images.cmake) 配置。手工搭建 MRS 工程时，记得同时核对 C 文件、汇编和链接脚本。

- C 和预处理汇编都要能找到 `ports/threadx/qingke/i/` 和 `ports/threadx/qingke/`。编入 [i/user.c](../ports/threadx/qingke/i/user.c)，让它与 [dispatch.c](../ports/threadx/qingke/dispatch.c)、[i/context.S](../ports/threadx/qingke/i/context.S) 一起定义 `WCH_USER_MODE`。
- 每个跑 ThreadX 的核编入 [user_memory.c](../soc/dual/user_memory.c)，让 [boot.c](../boards/dual/boot.c)、应用代码和 [vectors.S](../soc/dual/vectors.S) 看到同一个宏。只做 V5F 唤醒引导的 `v5f_boot` 不需要加。
- 汇编文件扩展名必须用大写 `.S`，GCC 才会先运行 C 预处理器。
- 源码里多处使用 `#ifdef WCH_USER_MODE` 和 `#ifdef WCH_PMP`。手工关闭功能时要删掉宏定义，写成 `#define WCH_USER_MODE 0` 仍然会进入条件分支。

刚改完启动文件或链接脚本时，可以先关闭 PMP 和快速 ECALL，用可信的计数器单独测换栈和 ECALL（软件依然检查入口和缓冲区范围，只是硬件不拦越界访存）：

```powershell
cmake --preset dual-user -B build/examples/mu-guide-switch -DWCH_PMP=OFF -DWCH_FAST_ECALL=OFF
cmake --build build/examples/mu-guide-switch --parallel 4
python tools/check.py build/examples/mu-guide-switch
```

### 2. 复位后确认 M 态入口并锁住芯片控制位

CH32H417 复位后通过执行一条 `mret` 跳进 `main()`。单步跟到这里时，重点看 `mepc`（目标地址）、`mstatus.MPP`（bit 12:11，`3` 为 M 态、`0` 为 U 态）和 `MPIE`（bit 7，`mret` 时复制到 `MIE` 决定中断开关）。要确认这次返回的目标特权级，必须在执行 `mret` **之前**查看 `MPP`，执行后硬件会改写该字段。

启动过程分四步完成：

1. [images.cmake](../cmake/dual/images.cmake) 在构建目录生成 EVT 启动汇编的副本，把初始化 `mstatus` 的 `0x6088`（原厂配置为 `MPP=0` 进 U 态且 `MPIE=1` 开中断）替换成 `0x7800`（单精度）或 `0x1800`（纯整数），让 `mret` 以 `MPP=3`（M 态）、`MPIE=0`（关中断）进入 `main()`。升级 EVT 时要重新核对这一行。
2. [boot.c](../boards/dual/boot.c) 的 `main()` 先关中断、清零 `0x804`（`INTSYSCR`），关闭硬件自动压栈和嵌套。混合态下同时清零 `mscratch`。V3F 初始化时钟，按模式唤醒 V5F。默认节拍为 V3F 的 SysTick0 和 V5F 的 SysTick1，切到硬件 TIM 时由 V3F 预先分配相应中断。
3. `tx_kernel_enter()` 调用 [dispatch.c](../ports/threadx/qingke/dispatch.c) 中的 `_tx_initialize_low_level()`，建好 4 KiB 中断栈和 1 KiB 空闲栈，随后调用 `wch_user_setup()`，最后才初始化节拍定时器。走到 `tx_application_define()` 时，特权锁和已启用的 PMP 已经就位。
4. `wch_user_setup()`（位于 [user_memory.c](../soc/dual/user_memory.c)）设置青稞的两个专用控制位：

```c
/* 清掉 CSR 0xBC0 第 5 位：关闭 U 态经 CSR 0x800 修改 MIE/MPIE 的通道。
 * 写 CSR 0x804 bit31=1、其余全 0：保持软件压栈，同时锁住该寄存器禁止 U 态修改。 */
__asm__ volatile("csrc 0xbc0, %0\ncsrw 0x804, %1" : : "r"(1u << 5), "r"(1u << 31) : "memory");
```

写入后立即读回两个寄存器，任何一项不符就停在 `wch_fault.code = 0xE2`。各控制位的定义见 [H417 参考手册第 4 章](https://www.wch.cn/downloads/CH32H417RM_PDF.html)。

### 3. 链接脚本中的三个地址符号

用户段由 [cmake/dual/user-mode.cmake](../cmake/dual/user-mode.cmake) 中的 `dual_user_sections()` 注入链接脚本。要调整区域大小直接改这个文件，`build` 目录下的 `v3f.ld` 和 `v3f.map` 用于核对生成结果。

| 输入段 | 放置位置 | 复位后由谁处理 |
| --- | --- | --- |
| `.wch_user.text`、`.wch_user.rodata` | `.highcode` 内，位于 `_highcode_vma_end` 之前 | EVT 启动代码从 Flash 搬到 SRAM，PMP 填写运行时的 SRAM 地址 |
| `.wch_user.bss` | `.bss (NOLOAD)` 内，位于 `_ebss` 之前 | 随普通 BSS 一起清零，显式加 `(NOLOAD)` 避免把全零用户栈写入 Flash |

代码区和数据区各导出 `start`、`used`、`end` 三个符号，地址范围按左闭右开 `[start, end)` 读取。以一份 V3F 用户数据区为例：

```text
__wch_user_data_start  0x20114000  ┐
                       ...         │ 已用 2048 B（user_stack），软件检查止于此处
__wch_user_data_used   0x20114800  ┤ 空栈顶 sp 可等于 0x20114800
                       ...         │ 剩余 6144 B 对齐留白，供后续扩容
__wch_user_data_end    0x20116000  ┘ PMP 硬件规则覆盖到此（共 8 KiB）
```

`used` 和 `end` 的边界含义不同，需要注意：

- 软件边界看 `used`。`user_buffer()` 校验系统调用缓冲区时，要求整段数据落在 `[start, used)` 内。空栈的 `sp` 可以等于 `0x20114800`，但拿 `0x20114800` 当起点传 4 字节消息会被拒绝。代码区同理，校验入口和 `ecall` 地址都用 `__wch_user_code_used`，防止把对齐填充当作指令执行。
- 硬件边界看 `end`。PMP 的 NAPOT 模式要求区域大小是 2 的幂且按自身大小对齐，因此 `used .. end` 之间的 6 KiB 空隙在硬件上对 U 态可写，不能把内核对象塞进这段空隙（`outside_user_data()` 检查内核对象时也按整个 `[start, end)` 拦截）。

脚本里的 `KEEP()` 用来防止链接器删掉未显式引用的用户段。以后需要扩容，把 `user-mode.cmake` 里的大小改成更大的 2 的幂（例如 `16384`），起点会自动按新大小对齐。除了确认 `ASSERT(used <= end)` 通过，还要检查两核各自的 `.map` 文件，避免对齐空隙挤占 C 库堆、启动栈或 AMP 共享区。

### 4. PMP 寄存器的编码和差异

[soc/dual/user_memory.c](../soc/dual/user_memory.c) 使用 RISC-V 的 NAPOT 模式描述自然对齐的 2 的幂区域。给定基址 `base` 和字节数 `size`，写给 `pmpaddrN` 的公式为（详见 [RISC-V 特权架构 PMP 章节](https://docs.riscv.org/reference/isa/v20240411/priv/machine.html#pmp)）：

```c
pmpaddr = (base >> 2) | ((size >> 3) - 1);
```

代入上面的 8 KiB 用户数据区（`base = 0x20114000`，`size = 0x2000`）：`0x20114000 >> 2` 得 `0x08045000`，`(0x2000 >> 3) - 1` 得 `0x03FF`，按位或结果是 `0x080453FF`。覆盖全部 4 GiB 地址空间的兜底项则是 `0x1FFFFFFF`。

PMP 匹配时编号小的项优先，因此放行区域排在前面，最后放一条无权限的 4 GiB 兜底规则拦截其余所有地址：

| 项号 | 范围 | V3F 权限（字节值） | V5F 权限（字节值） |
| --- | --- | --- | --- |
| 0 | 4 KiB 用户代码和只读常量 | 读、执行（`0x1D`） | 读、执行（`0x1D`） |
| 1 | 8 KiB 用户数据和用户栈 | 读、写（`0x1B`） | 读、写（`0x1B`） |
| 2 | 向量表独占的 1 KiB | 仅执行（`0x1C`） | 关闭（`0x00`） |
| 3 | 其余全部 4 GiB 地址 | 全部拒绝（`0x18`） | 全部拒绝（`0x18`） |

四个字节从低到高拼成 `pmpcfg0`，V3F 为 `0x181C1B1D`（`18`=NAPOT 无权限、`1C`=NAPOT+X、`1B`=NAPOT+RW、`1D`=NAPOT+RX），V5F 第 2 项关闭，为 `0x18001B1D`。`setup_pmp()` 先清 `pmpcfg0`，写完 `pmpaddr0..3` 再写 `pmpcfg0`，执行 `fence iorw, iorw` 和 `fence.i`，最后逐项读回核对，任何一项不符停在 `wch_fault.code = 0xE3`。

V3F 多出第 2 项是因为实板行为差异：在 V3F 上，U 态代码能正常执行，但 TIM6 中断一到来就报取指异常，故障地址为 `0x20100190`，减去向量表基址 `0x20100000` 再除以 4 正好是 TIM6 的向量号 `100`。V3F 从 U 态响应中断读取向量表项时会做取指权限检查，只给读权限不行，必须给执行权限。链接脚本因此给 V3F 的向量表单独留出 1 KiB 并只放开 X 权限，不连带放开紧跟在后面的内核函数（两核差异记录见 [user-mode.md](user-mode.md#pmp-的实际范围)）。

**隔离边界说明**：每个核只在启动时配一次 PMP，切线程不重配。同一核上的多个 U 线程共享一个用户数据区，可以互相读写彼此的数据和栈；授权表控制的是能否请求内核操作某个 ThreadX 对象，挡不住同一用户区内的直接访存。DMA 和跨核共享内存由 M 态驱动另行管理。这里只实现静态链接的用户线程，未接入 ThreadX Modules 动态加载。

## 四、用户线程是怎么第一次进 U 态的

### 1. 创建前检查与入口替换

[ports/threadx/qingke/i/user.c](../ports/threadx/qingke/i/user.c) 中的 `wch_user_thread_create()` 在创建前先做两轮校验：

1. 地址位置检查，失败返回 `TX_PTR_ERROR`。`TX_THREAD`、`wch_user_config`、`grants[]`、表里指向的每一个内核对象以及 `kernel_stack`，都不能落在 U 可写区 `[__wch_user_data_start, __wch_user_data_end)` 内；用户入口 `entry` 至少要有 2 字节落在已用代码区；用户栈整体落在已用数据区且至少 4 字节对齐。
2. 大小与对齐检查，失败返回 `TX_SIZE_ERROR`。两块栈首地址都要 16 字节对齐，用户栈大小必须是 16 的倍数，且 U 栈不小于 128 B、M 栈不小于 2048 B。

通过后，函数仍调用官方 `tx_thread_create()`，但把入口替换成汇编函数 `wch_user_run`，把参数替换成 `&counter`，栈传入内核栈 `producer_stack`。ThreadX 看到的仍是普通的 `TX_THREAD` 控制块，启动和自然返回都走官方的 `_tx_thread_shell_entry` 外壳，用户函数自己 `return` 时也能正常收尾进入 `TX_COMPLETED`。

### 2. 从 M 态外壳切入 U 态

第一次调度时，ThreadX 先在 M 态进入 `_tx_thread_shell_entry`，再由它调用 [context.S](../ports/threadx/qingke/i/context.S) 中的 `wch_user_run(&counter)`：

1. 在内核栈上保存一份“M 入口帧”，记下返回 `_tx_thread_shell_entry` 的地址 `ra`、参数 `a0`（即 `&counter`）以及内核的 `gp`、`tp`。后续系统调用要取 `&counter`，或者用户函数正常退出要回线程外壳，都从这份帧里读。
2. 往下再腾出一块 `user_context`（U 寄存器现场 + 16 字节扩展槽），调用 `wch_user_init()` 先整块清零，防止把内核寄存器残留值带给 U 态，再填入初值：

| `user_context` 字段 | 初始值 | 说明 |
| --- | --- | --- |
| `frame.x[0]` | `count_samples` 地址 | `x0` 恒为 0 不用存，该槽借来保存返回地址 `mepc` |
| `frame.x[1]` | `user_return` 地址 | 用户 `ra`，`count_samples` 返回后跳到这里发 `WCH_U_EXIT` |
| `frame.x[2]` | `WCH_INITIAL_STATUS & ~0x1800` | `x2` 槽借来保存 `mstatus`（清掉 `MPP` 准备进 U 态），调试时不要把它当 `sp` |
| `frame.x[3]`、`frame.x[10]` | 内核 `gp`、`counter.input` | 用户态的 `gp` 和入口参数 `a0` |
| `low`、`high`、`sp` | `user_stack` 下界、上界、初始栈顶 | 放在扩展槽内，空栈时 `sp = high` |

3. 进入 `.Lrestore_user`：把 `mstatus` 设为 `MPP=0`（U 态）、`MPIE=1`（开中断），把扩展槽起点地址写入 `mscratch`，恢复 `x1, x3..x31`，最后用 `lw sp, WCH_FRAME_SIZE(sp)` 装入用户栈顶，执行 `mret`。从下一条指令起，CPU 在 U 态运行 `count_samples()`。

### 3. 两块栈在内存里的布局

下面的地址来自拆分前的信号量示例，用 WCH GCC 12.2 构建，在 Unicorn 仿真中跟完 V3F 单核第一轮计数。第四至第六节用这份旧镜像说明地址和寄存器的变化。当前镜像的地址请按[第八节](#1-查出自己这份-elf-的断点地址)重新查找。RISC-V 栈向低地址增长，标注的“栈顶”是空栈初始 `sp`。

```text
M 态内核栈：producer_stack（2048 B）
0x201125E0  栈顶（空栈起点）
      ↓     ThreadX 线程外壳 _tx_thread_shell_entry 的栈帧
0x201125C0  进入 wch_user_run 时的 sp
      ↓     M 入口帧（272 B）：外壳返回地址、&counter、内核 gp/tp
0x201124B0  M 入口帧起点
      ↓     扩展槽（16 B）：依次存用户 sp、low、high、reserved
0x201124A0  扩展槽起点（U 态运行时，mscratch 指向这里）
      ↓     U 寄存器现场（272 B）：U 态的 x1..x31、f0..f31、fcsr、mepc、mstatus
0x20112390  user_context 起点（每次进 M 态服务前 sp 落回这里）
      ↓     M 态系统调用局部变量、队列副本 copy[]、中断帧
0x20111DE0  栈底

U 态用户栈：user_stack（2048 B）
0x20114800  栈顶（刚进 count_samples 时的 sp）
0x201147FC  局部变量 count（sw a0, 12(sp)）
0x201147F0  count_samples 开头 addi sp, sp, -16 之后的 sp
      ↓     后续用户函数调用空间
0x20114000  栈底
```

用户的寄存器现场始终保存在内核栈里，用户栈只给用户函数自己存局部变量和调用链。即使用户代码把 `sp` 改成了 0，触发异常或中断时，入口汇编仍能从 `mscratch` 读回 `0x201124A0`，减去 272 落回 `0x20112390`，安全保存出错现场。

对照 [frame.h](../ports/threadx/qingke/i/frame.h)，两套 ABI 在内核栈上固定占用的空间如下：

- 单精度（`rv32imafc / ilp32f`）：`272 + 16 + 272 = 560` 字节。
- 纯整数（`rv32imac / ilp32`）：`144 + 16 + 144 = 304` 字节。

这部分还没算下方 M 态系统调用和中途来中断占用的栈。纯整数快速主动切换的 80 B 帧不能用来替代这里的完整帧，切换到纯整数模式要让 C、汇编和链接库一起更换 ABI。

评估业务栈大小时，两块栈要分开测。ThreadX 自带的栈检查覆盖内核栈；用户栈由端口在每次从 U 态进入异常或中断时检查 `low <= sp <= high` 和 16 字节对齐，越界就终止该线程。如果越界前已经改坏了同一用户区里的其他变量，事后检查无法恢复。

## 五、等一次信号量，为什么要两次 `mret`

以下跟踪第二节的信号量教学片段，使用 TIM6 作为节拍源。当前 `dual-user` 示例可在 `wch_u_sleep()` 处观察相同的换栈和两次返回过程，服务号为 `a7 = 1`。

```text
  [U 态] count_samples() 装好参数 a7=4, a0=0, a1=-1，执行 ecall
             │  （硬件陷入异常：切到 M 态、关中断，sp 仍指向 U 栈）
             ▼
  [M 态异常] Ecall_U_Mode_Handler：用 mscratch 换到内核栈，清零 mscratch；
             保存最少必需寄存器，换回内核 gp/tp，将 mepc 设为 wch_ecall_save
             │
             ├──► 第 1 次 mret：退出异常态，留在 M 态并打开全局中断
             ▼
  [M 态线程] wch_ecall_save → wch_user_dispatch → tx_semaphore_get(&pulse)
             信号量为空，线程挂起切走，CPU 运行其他线程或 idle
             ...（10 ms 后 TIM6 触发节拍，on_timer 释放信号量，producer 重新就绪）...
             tx_semaphore_get 返回 TX_SUCCESS，结果写入用户帧 x[10]（用户 a0）
             │
             ├──► 第 2 次 mret：恢复用户寄存器、重设 mscratch、换回 U 栈，回到 U 态
             ▼
  [U 态] 落到 ecall 后下一条指令，带回 a0 = 0（TX_SUCCESS），执行 ++count
```

### 1. U 态传参与 `ecall`

[wch_user.h](../ports/threadx/qingke/i/wch_user.h) 把 `wch_u_semaphore_get()` 内联成装参数指令加一条 `ecall`：`a7` 放服务号（`4` 为 `WCH_U_SEMAPHORE_GET`），`a0..a4` 放参数（这里 `a0 = 0` 表示授权表第 0 项，`a1 = 0xFFFFFFFF` 表示 `TX_WAIT_FOREVER`），返回时端口只通过 `a0` 带回结果。注意 `mcause = 8` 是硬件报告的“U 态执行了 `ecall`”，和服务号 `a7 = 4` 是两码事。

### 2. 进异常先换栈

从 U 态进入异常时，`sp` 还指向用户栈。不能直接往 `sp` 压栈，也不能用普通 C 函数作第一层入口，编译器可能在函数开头就压栈。启用 `WCH_USER_MODE` 后，[wch_irq.h](../ports/threadx/qingke/wch_irq.h) 引入 [i/user_irq.h](../ports/threadx/qingke/i/user_irq.h) 的 `wch_push_frame`。它先关中断，再用 `csrrw sp, mscratch, sp` 交换两个值。

```asm
    csrci mstatus, 8
    csrrw sp, mscratch, sp        /* sp 拿到内核扩展槽地址，mscratch 暂存用户 sp */
    beqz  sp, .Lmachine           /* 换出来为 0 说明原本就在 M 态 */
    addi  sp, sp, -WCH_FRAME_SIZE /* 往下留出 U 寄存器帧，落回 user_context 开头 */
    sw    t0, WCH_T0(sp)          /* 腾出 t0 */
    csrrw t0, mscratch, zero      /* 取回用户 sp，同时把 mscratch 清零 */
    sw    t0, WCH_FRAME_SIZE(sp)  /* 保存用户 sp 到 ctx->sp */
```

对照前面 V3F 的地址，各步的值变化如下：

| 位置 | `sp` | `mscratch` |
| --- | --- | --- |
| 刚进 `Ecall_U_Mode_Handler` | `0x201147F0`（U 栈） | `0x201124A0`（M 栈扩展槽） |
| 执行 `csrrw sp, mscratch, sp` 后 | `0x201124A0` | `0x201147F0` |
| 减去 272 字节并保存 `t0` | `0x20112390`（`user_context` 开头） | `0x201147F0` |
| `csrrw t0, mscratch, zero` 并存入 `ctx->sp` | `0x20112390` | `0` |

平时在 M 态运行时 `mscratch` 为 `0`。外设中断打断 M 态代码时，交换后 `sp == 0`，汇编走 `.Lmachine` 分支把原 M 栈换回后再压帧。由于入口靠这个约定区分栈来源，驱动和调试代码都不能借用 `mscratch`。

### 3. 第 1 次 `mret`：退出异常，留在 M 态

`Ecall_U_Mode_Handler`、`HardFault_Handler` 和 `Break_Point_Handler` 共用入口。汇编先检查保存的 `mstatus.MPP` 确认来自 U 态并保存原始 `mepc`，只有 `mcause == 8` 的同步请求才走快速 ECALL。入口保存用户 `gp`/`tp`、换回内核的 `gp`/`tp`（单精度版同时保存用户 `fcsr` 并清零，避免用户舍入模式影响内核），再把 `mepc` 设为 `wch_ecall_save`（完整路径为 `.Lservice_thread`）、`mstatus` 设为 `MPP=3` 和 `MPIE=1`，执行第 1 次 `mret`。

不能在异常状态里直接等信号量，因为信号量要靠后续定时器中断触发，等待期间还要把 CPU 让给其他线程。执行完第 1 次 `mret` 后，CPU 退出硬件异常层级，停留在允许开中断、可抢占、可阻塞的 M 态线程上下文中，过程中没有新建服务线程。

### 4. 在 M 态调 ThreadX，等到第 10 个节拍

单步到 [user.c](../ports/threadx/qingke/i/user.c) 的 `wch_user_dispatch(ctx, config, cause, address)` 时，通用寄存器里装的是 C 函数参数：`a0` 是 `ctx`，`a1` 是从 M 入口帧偏移 `WCH_M_FRAME + WCH_INT_BASE + 40` 读出的 `&counter`，`a2` 是 `8`，`a3` 是 `mtval`。用户传入的原始参数在 `ctx->frame.x[10..14]`，服务号在 `ctx->frame.x[17]`。

`wch_user_dispatch()` 依次检查用户 `sp` 和 `ecall` 的 4 字节指令范围，再把保存的返回 PC `x[0]` 加 4（即使开启压缩指令，`ecall` 仍固定占 4 字节，不推进的话返回后会重复执行这条 `ecall`），然后由 `service_call()` 查授权表，把 `&pulse` 交给 `tx_semaphore_get()`。

```text
第 0 拍   pulse 为 0，_tx_semaphore_get 把 producer 挂入信号量等待链
          → 状态改为 TX_SEMAPHORE_SUSP，调用 _tx_thread_system_suspend
          → _tx_thread_system_return 保存当前 M 态现场，切走

第 10 拍  TIM6 推进节拍，软件定时器到期
          → ThreadX 定时器线程运行 on_timer()，调用 tx_semaphore_put(&pulse)
          → producer 重新就绪
          → 轮到 producer 时，恢复挂起前的 M 态现场，继续从 _tx_semaphore_get 返回
```

下断点观察 `_tx_thread_current_ptr` 时，进 `on_timer()` 指向 `_tx_timer_thread`，回到 `wch_user_dispatch()` 时才再次指向 `producer`。

### 5. 第 2 次 `mret`：返回用户代码

`wch_user_dispatch()` 把 `service_call()` 的结果写入 `ctx->frame.x[10]`，自身返回 `0`。成功时两个值恰好都是 0，调试时注意区分：`ctx->frame.x[10]` 是带回给用户 `a0` 的系统调用状态码（超时、越权等错误也从这里返回）；`wch_user_dispatch()` 自己的返回值表示控制流，返回 `0` 说明继续跑 U 代码，返回 `1` 说明用户函数发了 `WCH_U_EXIT`，应丢弃 `user_context` 恢复 M 入口帧回到 ThreadX 外壳。

快速路径先在 `wch_ecall_restore` 恢复大部分寄存器，到 `wch_ecall_commit` 才关中断，写回推进后的 `mepc`（`0x2010702E + 4 = 0x20107032`）、`fcsr`、`mstatus`（`MPP=0, MPIE=1`）和 `mscratch`（`0x201124A0`），恢复 `gp`/`tp`/`t0`，最后换回用户 `sp` 并执行第 2 次 `mret`，落到 `0x20107032` 开始执行 `++count`。

这里统计的两次 `mret` 只包含系统调用本身。中间发生节拍中断、阻塞或线程切换时，还会经过其他 `mret`。

### 6. 快速路径的优化与抢占安全性

关闭 `WCH_FAST_ECALL` 时，入口和出口全程关中断保存和恢复全部寄存器，高优先级外设中断需要等待更久。默认打开 `WCH_FAST_ECALL=ON` 后做了两项精简：

- 按 [RISC-V 函数调用约定](https://riscv-non-isa.github.io/riscv-elf-psabi-doc/#_register_convention)，`s0..s11`（以及单精度下的 `fs0..fs11`）由被调函数负责保护，同步 `ecall` 的汇编不再重复存取，单精度每个方向省 24 次寄存器访存，纯整数省 12 次。
- 入口关中断期间只保存换栈、换内核环境和退出异常马上要用的寄存器，其余临时寄存器留到第 1 次 `mret` 开中断之后在 `wch_ecall_save` 中保存；返回时也先在 `wch_ecall_restore` 开着中断恢复，最后进入 `wch_ecall_commit` 才关中断提交返回现场。

在 `wch_ecall_save` 或 `wch_ecall_restore` 执行途中若发生外设中断，此时 `sp` 已经指向内核栈且 `mscratch` 已清零，中断入口会在当前 `sp` 更低地址压入一份完整的 M 态中断帧，不会覆盖上方未保存完的 U 帧，调度器也只操作这份完整 M 帧。下次切回时，CPU 继续跑完剩下的保存或恢复指令。

开中断前必须已经换好内核栈并清零 `mscratch`。写入最终的 `mepc`、重设 `mscratch` 和换回用户 `sp` 必须留在关中断之后，否则 `mepc` 可能被中途到来的中断改写。异步外设中断可能打断任意指令，仍按完整帧处理。

## 六、发队列时，为什么要多拷贝一次

`count` 加一后，U 线程调用 `wch_u_queue_send(SEND_COUNT, &count, TX_WAIT_FOREVER)`。下面保留信号量教学片段的地址和 `SEND_COUNT = 1`，当前两个可运行示例都传 `a0 = 0`。比较两处的 `a1`，可以看到同一条消息在两块栈中的地址。

| 断点 | `a0` | `a1`（消息地址） | `a2`（等待时间） |
| --- | --- | --- | --- |
| U 态发队列的 `ecall`（`a7 = 6`） | `1`（授权下标） | `0x201147FC`（U 栈上的 `&count`） | `0xFFFFFFFF` |
| M 态 `_tx_queue_send` 入口 | `0x20112758`（`&messages`） | `0x20112330`（M 栈上的副本） | `0xFFFFFFFF` |

如果队列已满，发送线程会挂起。稍后另一个线程取走一条消息时，ThreadX 可能在对方线程里读取发送方当初交给它的指针来完成复制。如果直接把 U 栈地址 `&count` 交给 ThreadX，等待期间同核的其他 U 线程就能改写这块内存。[user.c](../ports/threadx/qingke/i/user.c) 的 `queue_call()` 因此先拷贝到本线程的 M 态内核栈：

```c
static UINT queue_call(TX_QUEUE *queue, UINT service, ULONG *buffer, ULONG wait)
{
    ULONG copy[TX_QUEUE_MESSAGE_MAX_SIZE];       /* 当前线程的 M 态内核栈，U 态不可访问 */
    UINT words = queue->tx_queue_message_size;
    if (!words || words > TX_QUEUE_MESSAGE_MAX_SIZE)
        return TX_SIZE_ERROR;
    UINT bytes = words * sizeof(ULONG);
    if (!user_buffer((uintptr_t)buffer, bytes))  /* 4 字节对齐、在用户数据区内、防回绕 */
        return TX_PTR_ERROR;
    if (service == WCH_U_QUEUE_SEND)
    {
        memcpy(copy, buffer, bytes);
        return tx_queue_send(queue, copy, wait); /* 挂起期间本线程内核栈保持有效 */
    }
    UINT status = tx_queue_receive(queue, copy, wait);
    if (status == TX_SUCCESS)
        memcpy(buffer, copy, bytes);
    return status;
}
```

这里有三处细节：

- `user_buffer()` 先确认 `start <= address < end`，再判断 `bytes <= end - address`，避免直接算 `address + bytes` 时发生整数回绕。
- 队列只负责按字节复制消息内容。如果消息里装的是一个地址，M 态不能因为数据来自队列就直接解引用；传采样值、编号、长度这类普通数据最稳妥。
- 示例中 `print_count` 优先级是 5，`count_samples` 是 10，且 `print_count` 原本就在等消息。单步执行 `tx_queue_send()` 时，高优先级的 `print_count` 会立刻抢占运行、取完消息再挂起，之后才轮到 `count_samples` 返回 U 态，这是正常现象。

### 扩充新系统调用的检查顺序

如果要新增一个目前未封装的 ThreadX API，可以参考 `wch_u_flags_get`（事件标志等待），它比队列多一个容易漏掉的细节：未等到目标事件时，ThreadX 也可能写回当前标志值。新增接口按四步核对：

1. 在 [wch_user.h](../ports/threadx/qingke/i/wch_user.h) 的 `wch_user_service` 末尾追加服务号，写好内联封装并定下 `a0..a4` 参数顺序（`wch_u_flags_get` 用 `a0` 传句柄、`a1` 传掩码、`a2` 传选项、`a3` 传输出地址 `actual`、`a4` 传等待节拍）。
2. 若涉及内核对象，在 [user.c](../ports/threadx/qingke/i/user.c) 的 `valid_grants()` 中补上控制块大小检查，再给需要的线程配置授权项（像 `WCH_U_TIME_GET` 这样的无对象服务不需要授权项）。
3. 在 `service_call()` 中校验权限与缓冲区，用 M 态临时变量中转并调用官方 API，逐一核对每种返回值下输出参数的语义。`tx_event_flags_get()` 在 `TX_SUCCESS`、`TX_NO_EVENTS`、`TX_WAIT_ABORTED`、`TX_DELETED` 四种返回值下都会写回 `actual`，不能照搬队列接收只在 `TX_SUCCESS` 拷贝的做法。
4. 用同一组输入对照运行 M 态原 API 和 U 态封装，比较返回码、输出数据和唤醒顺序，再补测错误句柄、越界地址、超时和等待中止。新服务的回归放进本地 `tests/dual/`，不改动计数示例。

## 七、外设中断怎么接，线程不动了怎么查

### 1. 接入外设中断

只要某个外设中断有可能在 U 线程运行时触发，即便中断里只收一个字节、完全不调 ThreadX，也必须经过统一的换栈入口。否则进入中断时 `sp` 仍指着用户栈、`gp` 也可能被用户代码改过，普通 C 中断函数一压栈就会踩坏用户栈。

H417 启动时配置 `mtvec = _vector_base | 3` 使用地址向量表。先确认启动文件里的弱符号已被端口覆盖，特别是 3 号 `HardFault_Handler`、8 号 `Ecall_U_Mode_Handler` 和 9 号 `Break_Point_Handler`。节拍与软件中断绑定在 [soc/dual/vectors.S](../soc/dual/vectors.S) 中。要加 USART2 接收中断时，在同一个大写 `.S` 汇编文件里加一行即可：

```asm
/* @brief USART2 先经过统一的换栈入口，再调用普通 C 回调 serial_rx_isr。 */
WCH_THREADX_IRQ USART2_IRQHandler, serial_rx_isr
```

这行只完成向量绑定。外设时钟、引脚、中断分配和使能仍要在 M 态配好，回调写成普通函数 `void serial_rx_isr(void)`，按手册读取数据并清除中断源，不要加 `interrupt` 属性，不要阻塞，也不要手动开启嵌套（示例里 PA2 为轮询发送，本身不需要这行）。

[wch_irq.h](../ports/threadx/qingke/wch_irq.h) 和 [context.S](../ports/threadx/qingke/i/context.S) 在中断进出时还处理了三件事：

- 取回调地址时使用 `.option norelax`，强制链接器生成 PC 相对寻址，避免依赖用户态的 `gp`。
- 中断打断 U 态时，如果顺带检测到用户 `sp` 越界或未按 16 字节对齐，`wch_irq_entry` 会跳到 `.Lbad_stack` 转交 `wch_user_dispatch`（记为 `cause = 0xFFFFFFFF`）终止该线程，不带着坏栈返回。
- 退出最外层中断（`_tx_thread_system_state == 0`）、允许抢占且当前线程与待运行线程不同时才切换。最终回到 M 态还是 U 态，取决于**被选中那一帧保存的 `MPP`**，不能按“这是否是一个用户线程”来判断。打断 U 态里的 `++count` 下次应回 U 态；打断 M 态里的 `queue_call()` 下次必须先回 M 态完成系统调用。

### 2. 线程停住时按三类情况排查

| 现象 | 故障类别 | 排查位置与系统行为 |
| --- | --- | --- |
| 计数线程为 `TX_COMPLETED`，且 `wch_user_fault.count == 0` | 1. 用户调用返回错误码 | 先看休眠和发送消息两条 `ecall` 返回后的 `a0`。本例遇错直接 `return`，经 `user_return → WCH_U_EXIT` 退出 |
| `wch_user_fault.count > 0` | 2. 用户异常或用户栈越界 | 查看本核 `wch_user_fault` 的 `thread`、`cause`、`pc`、`address`、`sp`。出错线程进入 `TX_TERMINATED`，其他线程继续运行 |
| 整核停住，`wch_fault.code != 0` | 3. M 态内核故障 | 查看 `wch_fault.{code, pc, cause, status}`，全核停机等待调试器接入 |

只有 [user_amp.c](../examples/dual/user_amp.c) 会在队列等待超时后记录 `counter stopped`，末尾数值是本核最近的 `wch_user_fault.cause`。官方板只有 V3F 能输出该行。若数值为零，先检查 U 线程状态和 `ecall` 的返回值。`0x13`（`TX_CALLER_ERROR`）提示核对句柄和授权动作，`0x03`（`TX_PTR_ERROR`）提示核对缓冲区边界和对齐。参见[计数停止时的 AMP 握手](../examples/dual/README.md#计数停止时的-amp-握手)。

确属第 2 类用户异常时，对照下表查 `wch_user_fault.cause`（`pc` 是触发异常的指令地址，`address` 通常是它要访问的数据地址，两者往往不同）：

| `wch_user_fault.cause` | 含义 | 排查方向 |
| --- | --- | --- |
| `1` | 取指访问异常 | U 态调用了内核区函数、库辅助函数，或 V3F 向量表 PMP 项未正确配置 |
| `2` | 非法指令 | U 态执行特权指令、访问 M 态 CSR（如 `mscratch`），或纯整数构建编入了浮点指令 |
| `5` | 读访问异常 | U 态读取内核数据、外设寄存器，或常量漏加 `WCH_USER_CONST` |
| `7` | 写访问异常 | U 态写内核数据、外设寄存器，或往只读区写入 |
| `0xFFFFFFFF` | 端口判定的用户栈异常 | 检查用户 `sp` 是否超出 `[low, high]`，或未按 16 字节对齐 |

属于第 3 类 M 态故障时，先查 `wch_fault.code`。栈错误通知注册失败或其他 M 态 API 返回非预期状态时，`0x20` 对应的 `wch_fault_detail` 保存 ThreadX 返回值。

- `0xE1`：中断系统栈底的 `0xA5A5A5A5` 哨兵被改写（ISR 栈溢出）。
- `0xE2`：青稞 CSR `0xBC0` 或 `0x804` 读回校验失败。
- `0xE3`：PMP 寄存器读回不一致。
- `0xE4`：终止出错用户线程后意外返回。
- `0xE6` 表明 ThreadX 检测到线程栈异常，`wch_fault_detail` 保存线程控制块地址。混合态下检查的是线程的内核栈。
- `0xF0`：NMI、M 态 `ecall` 或不可恢复的 M 态异常，入口会先切回启动栈 `_eusrstack` 再调用 `wch_panic(0xF0)`。

## 八、自己单步跟一遍，再上板验证

### 1. 查出自己这份 ELF 的断点地址

把 MounRiver Studio 3 里 WCH GCC 12 的 `bin` 目录加入当前 PowerShell 的 `PATH`。以下命令从当前 V3F 单核镜像提取 `count_samples()` 的所有 `ecall` 地址，再用 `addr2line -i` 展开内联调用。

```powershell
$elf = "build/examples/dual-user/v3f.elf"
riscv-wch-elf-nm -n $elf | Where-Object { $_ -match '__wch_user_|count_samples|user_stack|producer_stack|wch_ecall_' }
$dump = riscv-wch-elf-objdump -d --disassemble=count_samples $elf
$dump
$calls = $dump | ForEach-Object {
    if ($_ -match '^\s*([\da-f]+):.*\becall\b') { '0x' + $Matches[1] }
}
riscv-wch-elf-addr2line -f -i -e $elf @calls
```

编译器可能把循环条件放在函数后半段，按执行顺序设置断点。以下步骤对应当前 [user_mode.c](../examples/dual/user_mode.c)。

| 顺序 | 断点位置 | 观察内容 |
| --- | --- | --- |
| 1 | `count_samples` | 确认已在 U 态，`sp` 位于 `user_stack` 顶部 |
| 2 | `wch_u_sleep` 的 `ecall` | `a7 = 1`，`a0 = 1000`。AMP 镜像中为 `a0 = 10` |
| 3 | `wch_user_dispatch` | 已换到 M 栈且 `mscratch = 0`。核对 `ctx->sp` 和 `ctx->frame.x[0]` 保存的 U 栈指针及原 PC |
| 4 | `_tx_thread_sleep`、休眠 `ecall` 后一条指令 | 线程挂起，等待指定节拍后返回 U 态，确认 `a0 == TX_SUCCESS` |
| 5 | `wch_u_queue_send` 的 `ecall`、`_tx_queue_send` | 用户侧 `a7 = 6`、`a0 = 0`。对照两处 `a1`，检查 U 栈地址和 M 栈副本 |
| 6 | 发队列 `ecall` 后一条指令 | 确认 `a0 == TX_SUCCESS`，然后进入下一轮休眠 |

调试 AMP 时分别加载 `amp_v3f.elf` 和 `amp_v5f.elf`。两核各有独立的 `producer`、授权表、`wch_user_fault` 和 ThreadX 内核，V3F 的句柄在 V5F 上没有对应含义。需要对照两核时先同时暂停，单核长时间停住可能触发对端 5 秒超时（`0xA1`）。要在 MRS3 中查看工程，运行 `python tools/mrs.py build/examples/dual-user`。

### 2. 在板上看计数器输出

把 PA2 接到 WCH-LinkE 串口的 RX，两边共地，串口设为 115200、8N1。下面这条命令会覆盖板上固件。只跑一个核时，把 `amp` 换成 `v3f` 或 `v5f`。

```powershell
python tools/flash.py build/examples/dual-user amp --flash
```

V5F 单核使用带 V3F 引导的 `v5f_pair.bin`，`v5f_boot` 唤醒 V5F 后休眠。AMP 使用 `amp_pair.bin`，两核各跑一套计数器，只有 V3F 从串口输出。下面是 AMP 每满 100 条消息时的一组示意输出。

```text
3 count 00000001
3 peer 00000032
```

正常运行时 `count` 约每秒加一，`peer` 是已确认的对端序号，具体数值随两核执行进度变化。当前示例不打印 `M/U PMP` 模式行。可从 `CMakeCache.txt` 确认 `WCH_PMP` 的配置，硬件保护效果仍要在实板上读回 PMP 权限并验证越界读、写和取指异常。

## 九、换到另一颗青稞 MCU，哪些地方要重做

移植到其他青稞芯片前，先查目标芯片手册确认四项硬件条件：内核是否支持 U 态以及异常入口、硬件压栈和返回规则；是否有可用的 PMP、支持几项及最小粒度（没有可用 PMP 时，即便能切到 U 态也不能沿用本文的内存隔离方式）；`0x804`、`0xBC0` 的位定义和中断向量号需要按目标手册逐项核对；中断查向量表时是否经过 PMP 权限检查（类似 H417 V3F 那条 1 KiB 向量表取指项，以实测为准）。

动手移植时建议分五步推进，每步出问题只查该步新增的代码：

1. 关闭 `WCH_FAST_ECALL` 和 `WCH_PMP`，先把纯 M 态的系统节拍和中断抢占跑稳。
2. 写一个只调用一次 `wch_u_time_get()` 就返回的 U 态入口，在入口和返回处各设断点，确认线程最终进入 `TX_COMPLETED`，先打通“进 U → 进 M → 回 U → 回 ThreadX 外壳”整条路径。
3. 让 U 线程等待初值为 0 的信号量，确认真正挂起过，再测高优先级线程的抢占。
4. 打开 PMP 跑越界读写与取指用例，确认只终止出错线程，其他线程照常运行。
5. 最后打开 `WCH_FAST_ECALL=ON`，复跑前面全部测试。
