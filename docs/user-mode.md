<!-- SPDX-License-Identifier: Apache-2.0
     @file user-mode.md
     @brief 双核与单核青稞的用户线程接口、授权、栈、核级能力矩阵和 PMP 范围速查。 -->

# 青稞 M/U 与 PMP 接口速查

默认固件里所有线程都在 M 态（`WCH_USER_MODE=OFF`、`WCH_PMP=OFF`）。开启混合运行后，ThreadX、驱动、定时器回调和中断仍在 M 态。应用可以逐个选择哪些线程进入 U 态。线程优先级、时间片和阻塞规则仍由 ThreadX 管理。

要看完整代码和换栈过程，跟着 [M/U 移植教程](user-mode-porting.md) 走一遍。写应用时，先看下面的核级支持范围、创建参数和[可用服务](#用户线程可以调用哪些服务)。

## 构建开关

[dual-user](../examples/dual/README.md#体验-mu-混合态与-pmp) 与 [single-user](../examples/single/README.md) 预设分别用于双核和单核的 M/U + PMP 示例。只启用 `WCH_USER_MODE` 时可以调试换栈，硬件内存隔离还需要 `WCH_PMP`。

| CMake 选项 | 默认 | 打开后的作用 |
| --- | --- | --- |
| `WCH_USER_MODE` | OFF | 编入用户线程、双栈切换、ECALL 和用户故障处理 |
| `WCH_PMP` | OFF | 给 U 态划定能读、写、执行的物理地址范围。必须先开 `WCH_USER_MODE` |
| `WCH_FAST_ECALL` | ON | 只在混合态生效。允许中断打断部分寄存器的保存和恢复。关掉后使用原来的完整路径 |
| `WCH_USER_CODE_SIZE` | `auto` | 单核专用：Flash 中 U 代码区字节数（`auto` 或 2 的幂，默认 4 KiB，32 KiB Flash 为 2 KiB） |
| `WCH_USER_DATA_SIZE` | `auto` | 单核专用：SRAM 中 U 数据区字节数（`auto` 或 2 的幂，开启 PMP 时按 RAM 分档 1/2/4/8 KiB） |

## 各内核 M/U 与 PMP 支持矩阵

| 内核 | 涵盖芯片 | M/U 切换 | 硬件 PMP | 实测 / 当前状态 |
| --- | --- | --- | --- | --- |
| **V3F + V5F（双核）** | CH32H415 / H416 / H417 | 支持 | 4 区域 | **已实板验证**（`CH32H417QEU6`） |
| **V4F** | CH32V303 / V305 / V307 / V317 | 支持 | 4 区域 | **已实板验证**（`CH32V307VCT6`，整数 + 硬浮点 FPU） |
| **V4C** | CH32L103 / M103 / V208 / X033 / X035 / CH591 / CH592 / CH643 | 支持 | 4 区域 | 离线编译与仿真通过，待实板核对 CSR 与 PMP |
| **V4A** | CH582 / CH583 | 支持 | 4 区域 | 离线编译与仿真通过，待实板核对 CSR 与 PMP |
| **V3C** | CH570 / CH572 / CH581 / CH584 / CH585 / CH586 / CH587 / CH595 / CH596 | 支持 | 4 区域 | 离线编译与仿真通过，待实板核对 CSR 与 PMP |
| **V3F（单核）** | CH32X305 / X315 | 支持 | 4 区域 | 离线编译与仿真通过（含 FPU 与向量表 X 槽），待实板核对 |
| **V3V** | CH32V407 / V467 | 支持 | 4 区域 | 离线编译与仿真通过，待实板核对 CSR 与 PMP |
| **V4B** | CH32V203（除 CCT6） | 支持 | 无（硬件 0 区域，配置期拒绝 `WCH_PMP`） | 离线编译与仿真通过（含 10 KiB RAM） |
| **V3B** | CH32M030 / V203CCT6 / V205 | 支持 | 无（硬件 0 区域，配置期拒绝 `WCH_PMP`） | 离线编译与仿真通过（含 12 KiB RAM） |
| **V4J** | CH564 | **TBD** | **TBD** | 原厂启动锁占 `pmp0/1` 且异常符号非标，暂不开放 |
| **V2A / V2C / V3A** | CH32V003 / V006 / V103 / CH569 / CH573 / CH641 等 | 不支持 | 无 | 硬件仅支持 M 态，配置期拒绝 |

> [!NOTE]
> **单核与双核的硬件 CSR 差异**：
> - 青稞 V4（经 `CH32V307VCT6` `V4F` 真机实测）：`0xBC0` bit 5 置 `1` 屏蔽 U 态 `0x800`（`gintenr`）中断映射（U 态读回 0 且无法通过 `0x800` 关断全局中断）；`0x804`（`INTSYSCR`）高 16 位为保留只读 0，硬件未提供 bit 31 锁定；U 态响应中断不经 PMP 检查向量表，Slot 2 关闭（`pmpcfg0 = 0x18001B1D`）。
> - 单核 U 代码与常量统一放在 **Flash XIP**（`_etext` 之前，零 SRAM 占用），U 数据与用户栈放在 SRAM `.bss (NOLOAD)` 内；关闭 `WCH_PMP` 时不做 NAPOT 尺寸补齐以节省小 RAM 空间；≤12 KiB RAM 开启 `WCH_USER_MODE` 时自动启用 `TX_TIMER_PROCESS_IN_ISR`。

## 怎样加一个用户线程

在 M 态先创建通信对象，再按[双核混合态示例](../examples/dual/user_mode.c)或[单核混合态示例](../examples/single/user_mode.c)填好 `wch_user_config`，调用 `wch_user_thread_create()`。普通 `tx_thread_create()` 仍创建 M 线程。定义见 [wch_user.h](../ports/threadx/qingke/i/wch_user.h)。

| 参数 | 放哪里 | 怎么填 |
| --- | --- | --- |
| `thread`、`name`、`config` | M 区 | 线程控制块、名称和配置要在线程运行及挂起期间一直有效 |
| `config.entry`、`config.input` | 入口函数在 U 代码区 | `config.input` 会传给 `void entry(ULONG)`。用 `WCH_USER_CODE` 标记入口和它调用的用户函数，显式常量用 `WCH_USER_CONST` |
| `config.stack`、`config.stack_size` | U 数据区 | 用户栈用 `WCH_USER_DATA` 声明，至少 128 字节，大小取 16 的倍数 |
| `kernel_stack`、`kernel_size` | M 区 | 内核栈给 ThreadX 和系统调用使用，至少 2048 字节 |
| `config.grants`、`config.grant_count` | M 区 | 传授权表和条目数。对象控制块和队列底层存储也放在 M 区 |
| `priority`、`threshold`、`time_slice`、`auto_start` | 创建参数 | 沿用 ThreadX 的优先级、抢占阈值、时间片和启动设置 |

两块栈的起始地址都要按 16 字节对齐，每个线程独占自己的两块栈。示例各分 2 KiB。ThreadX 栈检查覆盖内核栈，端口在异常入口检查用户 `sp`。内核栈还得容纳两份完整帧和 16 字节扩展槽，单精度共 560 字节，纯整数共 304 字节。内核调用和异步中断需要另留空间。

## 用户线程可以调用哪些服务

每个授权项只允许一种操作。例如 `{WCH_U_QUEUE_SEND, &messages}` 只允许发送。U 线程传入这项在本线程授权表里的下标。拿同一个下标去收消息会返回 `TX_CALLER_ERROR`。

用户线程使用 [wch_user.h](../ports/threadx/qingke/i/wch_user.h) 的内联函数。直接调用普通 `tx_*`、串口打印、外设驱动或未放进用户区的库函数，可能在取指或读写时触发异常。编译器生成的跳转表、字符串常量和辅助函数也要检查链接映射。

| 服务 | U 态入口 | 说明 |
| --- | --- | --- |
| 线程和时间 | `wch_u_sleep`、`wch_u_relinquish`、`wch_u_time_get` | 不需要对象句柄 |
| 信号量 | `wch_u_semaphore_get`、`wch_u_semaphore_put` | 取得和释放分别授权 |
| 队列 | `wch_u_queue_send`、`wch_u_queue_receive` | 消息缓冲区放在用户栈或 `WCH_USER_DATA`，按 4 字节对齐，大小由建队时的字数决定 |
| 互斥锁 | `wch_u_mutex_get`、`wch_u_mutex_put` | 沿用 ThreadX 的所有权和优先级继承 |
| 事件标志 | `wch_u_flags_get`、`wch_u_flags_set` | 支持等待和按选项清除。没有等到事件也会返回当前标志 |

等待期间，队列收发和事件等待使用内核栈上的中转变量。线程醒来先继续 M 态调用，结束后再回到 U 态。具体看[阻塞和唤醒过程](user-mode-porting.md#五等一次信号量为什么要两次-mret)。

## PMP 的实际范围

[链接布局](../cmake/dual/user-mode.cmake) 使用代码的 SRAM 运行地址。用户代码和常量随 EVT 的 `.highcode` 一起搬运，用户零初始化数据和栈随 `.bss` 清零。[硬件初始化](../soc/dual/user_memory.c) 在每个核运行调度器前执行一次，读回不一致就停机。V5F 单核运行时的 V3F 引导镜像不启用混合态。

| 编号 | V3F | V5F |
| --- | --- | --- |
| 0 | 4 KiB 用户代码和常量，读、执行 | 同左 |
| 1 | 8 KiB 用户数据和栈，读、写 | 同左 |
| 2 | 向量表独占的 1 KiB，只允许取指 | 关闭 |
| 3 | 拒绝其他地址 | 同左 |

区域按自身大小对齐。增加用户线程时，先算清所有用户栈和数据能否放进 8 KiB。需要扩容可在链接布局中修改二次幂大小，重新构建后核对 map 文件里的区域大小和起始地址对齐情况。内核内存、外设、AMP 控制区都不对 U 线程直接开放。

[H417 应用手册](https://www.wch.cn/downloads/CH32H417RM_PDF.html) 第 4.3 节列出了两个核的 PMP。[CH32H417EVT-1.81](https://www.wch.cn/downloads/CH32H417EVT_ZIP.html) 的 `EXAM/CPU/PMP/Common/hardware.c` 示例会在 V3F 上提前停机。在本仓库打开 `WCH_PMP` 后，V3F 和 V5F 都支持这套保护。V3F 从 U 态响应中断时还会检查向量表项的取指权限，因此要给向量表单独留出 1 KiB。具体地址和排查方法见[移植教程](user-mode-porting.md#4-pmp-寄存器的编码和差异)。

**同一核内的 U 线程共享用户区，可以互相读写数据和栈。** PMP 控制 CPU 访问，DMA 和跨核共享内存由 M 态驱动管理。两核各有自己的 ThreadX 实例和授权表。当前支持静态链接的用户线程，尚未接入 ThreadX Modules 动态装载。

## 用户线程停止时查哪里

| 现象 | 先看哪里 |
| --- | --- |
| 创建或调用返回 `TX_PTR_ERROR`、`TX_SIZE_ERROR` | 检查入口、两块栈和缓冲区的范围、大小和对齐。配置检查见 [user.c](../ports/threadx/qingke/i/user.c) |
| 返回 `TX_CALLER_ERROR` | 检查句柄下标及其授权的操作是否匹配 |
| 线程状态为 `TX_COMPLETED` | 用户入口已经返回。示例遇到 API 错误也会主动返回，先查最后一次调用的结果 |
| 线程状态为 `TX_TERMINATED` 且 `wch_user_fault.count` 增加 | 看本核最近一次用户异常的 `thread`、`cause`、`pc`、`address` 和 `sp` |
| 内核停在 `wch_panic` | 查 [wch_fault.code](porting.md#九调试排错与常见故障码) |
