<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 青稞端口的公共代码和 RV32I、RV32E 上下文选择。 -->

# 青稞 RV32 端口（`ports/threadx/qingke/`）

改线程调度、节拍或外设中断绑定，先看本目录。改寄存器保存、栈帧偏移和异常返回，按编译器使用的 ABI 进对应子目录。

| 目录 | 适用配置 |
| --- | --- |
| [i/](i/README.md) | RV32I，32 个通用寄存器。`ilp32` 走纯整数，`ilp32f` 保存单精度浮点现场。H417 的 M/U 支持也在这里 |
| [e/](e/README.md) | RV32E，16 个通用寄存器。`ilp32e` 只用整数和 M 态，适用于 V2A、V2C |

## 公共文件

| 文件 | 用途 |
| --- | --- |
| [tx_port.h](tx_port.h) | 引入所选的 `frame.h` 和 ThreadX 公共头，定义端口版本、类型及临界区操作。为 NetX Duo 的 [BSD 组件](../../../cmake/README.md#选择-netx-duo-示例与-addons)定义 `WCH_NETX_BSD` 后，通过 `TX_THREAD_USER_EXTENSION` 提供每线程的 `bsd_errno` |
| [dispatch.c](dispatch.c) | 检查 C 和汇编的帧偏移，建立线程首帧和中断栈，按 ThreadX 的就绪指针、抢占保护和中断层数决定返回哪个线程 |
| [wch_irq.h](wch_irq.h) | 在 `.S` 中用 `WCH_THREADX_IRQ` 绑定向量和普通 C 回调。纯 M 态直接入栈，混合态先走 [i/user_irq.h](i/user_irq.h) 换栈 |
| [wch_fault.h](wch_fault.h) | 单核与双核共用的统一故障码常量及 `wch_panic()` / `wch_panic_detail()` / `wch_panic_hook()` 声明 |
| [compact_tick.h](compact_tick.h) | 用 C 推进时钟、处理到期定时器和时间片。RV32E 必选，RV32I 可选 |

## 工程怎么选

[CMake](../../../cmake/ports/qingke.cmake) 根据 `WCH_MABI` 只选一套 `frame.h` 和 `context.S`。手工建工程时，把所选子目录和本目录一起加入 C、汇编的头文件搜索路径，编译该子目录的 `context.S` 和公共的 `dispatch.c`。不要递归添加整个目录，两套汇编定义了同名入口。原来导出的 MRS 3 工程请先重新配置，再[重新导出](../../../tools/README.md)。

接入会调用 ThreadX 或打断 U 线程的中断时，统一用 `WCH_THREADX_IRQ`。C 回调里清除中断源，不加 `interrupt` 属性，不手动开嵌套。退出时 `wch_irq_dispatch` 会检查中断栈底，哨兵损坏则以 `0xE1` 停核。

开启 [TraceX](../../../docs/tracex.md) 后，`tx_port.h` 通过高层初始化后的钩子调用 `dispatch.c` 中的 `wch_trace_init()`。统一中断入口在 ISR 状态内记录进入、退出事件，线程挂起和恢复等事件由上游 ThreadX 记录。
