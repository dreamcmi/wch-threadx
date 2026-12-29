<!-- SPDX-License-Identifier: Apache-2.0
     @file user-mode.md
     @brief 青稞 M/U 混合特权级与 PMP 内存保护的支持范围、接口用法和移植要点。 -->

# 青稞 M/U 用户态与 PMP 指南

默认情况下 ThreadX 和所有业务线程都在机器态（M 态）运行（`WCH_USER_MODE=OFF`、`WCH_PMP=OFF`）。打开混合态后，内核、驱动、中断和定时器回调留在 M 态，应用可以逐个把业务线程放到用户态（U 态）。硬件内存隔离需要同时打开 `WCH_PMP`。

当前只支持静态链接的用户线程，未接入 ThreadX Modules 动态加载。同一核上的多个 U 线程共享同一块用户数据区，彼此之间可以互相读写，PMP 隔开的是 U 态和内核/外设。

## 哪些内核支持

| 内核 | 芯片系列 | M/U 切换 | 硬件 PMP | 当前状态 |
| --- | --- | --- | --- | --- |
| V3F + V5F（双核） | CH32H415 / H416 / H417 | 支持 | 4 区域 | **已实板验证**（`CH32H417QEU6`） |
| V4F | CH32V303 / V305 / V307 / V317 | 支持 | 4 区域 | **已实板验证**（`CH32V307VCT6`，整数 + 硬浮点） |
| V4C / V4A / V3C / V3F / V3V | CH32L103 / M103 / V208 / X033 / X035 / X305 / X315 / V407 / V467 / CH570～CH596 等 | 支持 | 4 区域 | 离线编译与仿真通过，待实板核对 CSR 和 PMP |
| V4B / V3B | CH32V203 / V205 / M030 | 支持 | 无（配置期拒开 `WCH_PMP`） | 离线编译与仿真通过（含 10～12 KiB RAM） |
| V4J | CH564 | 暂不开放 | 暂不开放 | 原厂启动锁占了 `pmp0/1` 且异常符号非标 |
| V2A / V2C / V3A | CH32V003 / V006 / V103 / CH569 / CH573 / CH641 等 | 不支持 | 无 | 硬件只有 M 态，配置期拒绝 |

## 构建开关与预设

仓库提供了 `dual-user`（H417）和 `single-user`（单核，无 PMP 的 V4B / V3B 追加 `-DWCH_PMP=OFF`）两个预设。相关 CMake 选项如下：

| 选项 | 默认值 | 作用 |
| --- | --- | --- |
| `WCH_USER_MODE` | `OFF` | 编入用户线程、双栈换栈、ECALL 分发和用户故障处理 |
| `WCH_PMP` | `OFF` | 开启硬件 PMP 隔离（必须先开 `WCH_USER_MODE`） |
| `WCH_FAST_ECALL` | `ON` | 同步 `ecall` 跳过 callee-saved 寄存器保存，缩短关中断时间；调试汇编时可关掉对照 |
| `WCH_USER_CODE_SIZE` / `WCH_USER_DATA_SIZE` | `auto` | 单核专用：U 代码区（Flash XIP）和 U 数据区（SRAM）大小，必须为 2 的幂 |

## 怎么把一个线程放到 U 态

先在 M 态建好队列、信号量等对象，再按 [wch_user.h](../ports/threadx/qingke/i/wch_user.h) 填好只读授权表和 `wch_user_config`，调用 `wch_user_thread_create()` 创建（完整示例见 [ThreadX/Platform/UserMode](../examples/ThreadX/Platform/UserMode/example.c) 及双核 AMP 混合态 [ThreadX/Platform/DualCoreAMP](../examples/ThreadX/Platform/DualCoreAMP/example.c)）。

`TX_THREAD` 控制块、内核栈（`>= 2048 B`，16 字节对齐）、`wch_user_config`、授权表 `grants[]` 以及所有被授权的内核对象都要放在 M 区，且声明为静态或全局变量，不能落在 U 数据区。用户入口和它调用的函数加 `WCH_USER_CODE`，显式常量加 `WCH_USER_CONST`，用户栈（`>= 128 B`，16 字节对齐）和无初值变量加 `WCH_USER_DATA`（带初值的数据由 M 态在线程启动前写入）。

句柄按“线程 + 动作”逐项授权。例如 `{WCH_U_QUEUE_SEND, &messages}` 只允许发送，不允许接收；U 态只传授权表下标，拿不到内核对象指针，越权调用会返回 `TX_CALLER_ERROR`。

U 态只能调用 `wch_user.h` 里的封装接口：

- 线程与时间：`wch_u_sleep`、`wch_u_relinquish`、`wch_u_time_get`（无需授权）
- 信号量：`wch_u_semaphore_get`、`wch_u_semaphore_put`
- 队列：`wch_u_queue_send`、`wch_u_queue_receive`（消息缓冲必须在用户栈或 `WCH_USER_DATA` 中，4 字节对齐）
- 互斥锁：`wch_u_mutex_get`、`wch_u_mutex_put`
- 事件标志：`wch_u_flags_get`、`wch_u_flags_set`

U 态不能直接调用普通 `tx_*`、串口打印或外设驱动，需要输出时通过队列发给 M 线程。还要留意编译器自动引入的辅助函数和只读表（如 64 位除法、大结构体 `memcpy` 或 `switch` 跳转表），它们若落在内核区，开启 PMP 后会触发取指或读异常。

## 底层原理与 PMP 布局要点

每个用户线程独占一块 U 栈和一块 M 内核栈。跑 U 态时 `mscratch` 指向内核栈上的扩展槽，在 M 态时 `mscratch` 为 0。一进入异常或中断，入口汇编（[user_irq.h](../ports/threadx/qingke/i/user_irq.h)）先关中断并执行 `csrrw sp, mscratch, sp` 切回可信内核栈，即便 U 态把自己的 `sp` 改坏也不会踩到内核。驱动和调试代码不能借用 `mscratch`。内核栈固定开销为单精度 560 B、纯整数 304 B，下面还要留出系统调用和中断帧空间。

一次阻塞式 `ecall` 会经过两次 `mret`：陷入异常并换到内核栈后，先用第 1 次 `mret` 退出异常态但留在 M 态开中断，以普通线程身份调用 ThreadX 阻塞等待；唤醒后把返回码写入用户帧 `a0`，再用第 2 次 `mret` 切回 U 态。队列收发会在内核栈上做一次 `memcpy` 中转，避免挂起期间缓冲被同核其他 U 线程改写。

PMP 使用 NAPOT 模式（区域大小必须为 2 的幂且自然对齐），前面几项放行，最后一项兜底拒绝其余 4 GiB。软件检查按实际已用边界 `__wch_user_*_used` 拦截，硬件按对齐后的 `__wch_user_*_end` 生效：

- H417：槽 0 为 4 KiB 代码/常量（RX，`0x1D`），槽 1 为 8 KiB 数据/栈（RW，`0x1B`），槽 3 拒绝其余地址（`0x18`）。V3F 在 U 态响应中断时会检查向量表的取指权限，因此 V3F 的槽 2 给向量表单独留 1 KiB 只执行权限（`0x1C`）；V5F 和 V4F 不查这项，槽 2 关闭。
- 单核：U 代码和常量放 Flash XIP（不占 SRAM），U 数据放 SRAM `.bss (NOLOAD)`；RAM `<= 12 KiB` 开启 M/U 时自动启用 `TX_TIMER_PROCESS_IN_ISR`。
- 青稞专用控制位：H417 清 `0xBC0` bit 5 并锁 `0x804` bit 31；V4F（CH32V307 实测）则是 `0xBC0` bit 5 置 1 才屏蔽 U 态 `0x800` 中断映射，且 `0x804` 无 bit 31 锁定。

只要某个外设中断有可能在 U 线程运行时触发，哪怕中断里完全不调用 ThreadX，也必须经过 `WCH_THREADX_IRQ` 换栈，不能写成普通 C 中断函数。

## 出错先查哪里

| 现象 | 原因和查法 |
| --- | --- |
| 创建或调用返回 `TX_PTR_ERROR` / `TX_SIZE_ERROR` | 入口、两块栈或消息缓冲越界、未对齐或大小不够，对照 [user.c](../ports/threadx/qingke/i/user.c) 核对参数 |
| 返回 `TX_CALLER_ERROR` | 授权表下标和调用的操作不匹配 |
| 线程变 `TX_COMPLETED` 且 `wch_user_fault.count == 0` | 用户入口函数自己返回（常见于接口报错后主动退出） |
| 线程变 `TX_TERMINATED` 且 `wch_user_fault.count > 0` | 查本核 `wch_user_fault` 的 `cause`、`pc`、`address`、`sp`：`1` 取指越界、`2` 非法或特权指令、`5` 读越界、`7` 写越界、`0xFFFFFFFF` 用户栈越界或未 16 字节对齐，其他线程照常运行 |
| 整核停机（`wch_fault != 0`） | 查 [ThreadX 故障码表](threadx.md#6-双核-h417-和排错速查)（`0xE2` CSR 校验失败、`0xE3` PMP 读回不一致、`0xE6` 内核栈溢出） |
