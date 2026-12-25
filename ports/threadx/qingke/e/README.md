<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief RV32E 上的线程切换和中断约定。 -->

# RV32E 上下文（V2A、V2C）

这里按 ILP32E 编译，处理器只有 x0～x15。V2A 用 `rv32ec`，V2C 用 `rv32ec_zmmul`。两者都以 M 态运行，不保存浮点或向量现场。

- [frame.h](frame.h) 是汇编和 C 共用的偏移表。异步中断和首次启动用 80 字节完整帧。x0 的槽存返回地址，x2 的槽存 `mstatus`，栈指针由帧地址还原。
- [context.S](context.S) 在中断入口保存现场，切到独立中断栈，退出时看目标线程的帧类型再执行 `mret`。`WCH_FAST_SWITCH` 打开后，线程主动交出处理器只用 32 字节，保留返回地址、状态、gp、tp、s0 和 s1。

[构建入口](../../../../cmake/ports/qingke.cmake)选中 `ilp32e` 后，调度、中断绑定和节拍仍用[上一级的公共代码](../README.md)。上游节拍汇编会访问 t3～t6，所以这里固定打开 `WCH_COMPACT_TICK`，用 [C 版节拍入口](../compact_tick.h)。手工建工程时，确认 `frame.h` 指向本目录，工程里没有 `i/context.S` 或 `tx_timer_interrupt.S`。
