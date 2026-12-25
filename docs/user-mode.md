<!-- SPDX-License-Identifier: Apache-2.0
     @file user-mode.md
     @brief CH32H417 的用户线程接口、授权、栈和 PMP 范围速查。 -->

# H417 的 M/U 接口速查

默认固件里所有线程都在 M 态。开启混合运行后，ThreadX、驱动、定时器回调和中断仍在 M 态。应用可以逐个选择哪些线程进入 U 态。线程优先级、时间片和阻塞规则仍由 ThreadX 管理。

要看完整代码和换栈过程，跟着 [M/U 移植教程](user-mode-porting.md) 走一遍。写应用时，先看下面的创建参数和[可用服务](#用户线程可以调用哪些服务)。

## 构建开关

[dual-user](../examples/dual/README.md#把计数线程切到-u-态) 预设让计数线程在 U 态运行，定时器和打印线程留在 M 态。只启用 `WCH_USER_MODE` 时可以调试换栈，硬件内存隔离还需要 `WCH_PMP`。

| CMake 选项 | 默认 | 打开后的作用 |
| --- | --- | --- |
| `WCH_USER_MODE` | OFF | 编入用户线程、双栈切换、ECALL 和故障处理 |
| `WCH_PMP` | OFF | 给 U 态划定能读、写、执行的物理地址范围。必须先开 `WCH_USER_MODE` |
| `WCH_FAST_ECALL` | ON | 只在混合态生效。允许中断打断部分寄存器的保存和恢复。关掉后使用原来的完整路径 |

## 怎样加一个用户线程

在 M 态先创建通信对象，再按[计数器示例](../examples/dual/app.c)填好 `wch_user_config`，调用 `wch_user_thread_create()`。普通 `tx_thread_create()` 仍创建 M 线程。定义见 [wch_user.h](../ports/threadx/qingke/i/wch_user.h)。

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

区域按自身大小对齐。增加用户线程时，先算清所有用户栈和数据能否放进 8 KiB。需要扩容可在链接布局中修改二次幂大小，重新构建并运行 `tools/check.py`。内核内存、外设、AMP 控制区都不对 U 线程直接开放。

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
