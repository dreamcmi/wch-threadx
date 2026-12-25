<!-- @file README.md
     @brief 青稞 RV32 端口的文件职责与协作方式。 -->

# 青稞 RV32 端口（`ports/threadx/qingke/`）

这里实现青稞 RV32 的上下文切换、PFIC 中断入口和可选的用户线程。默认使用 M 态。打开 `WCH_USER_MODE` 后，系统调用和外设中断在第一次写栈前用 `mscratch` 找回本线程的内核栈。

| 文件 | 内容 |
| --- | --- |
| [wch_user.h](wch_user.h) | 用户线程的配置、授权表和 `wch_u_*` 内联接口 |
| [user.c](user.c) | M 态的参数检查、对象授权、阻塞调用和用户故障处理，硬件设置见 [user_memory.c](../../../soc/ch32h417/user_memory.c) |
| [tx_port.h](tx_port.h) | 包含 `frame.h` 和上游 `tx_port_riscv32_common.h`，定义版本号 `_tx_version_id`，提供可选的 V5F 单条 CSR 临界区恢复覆盖（`WCH_SINGLE_CSR_RESTORE`） |
| [frame.h](frame.h) | C 和汇编共用的栈帧常量表，在预处理期核对指令集与 ABI（拒绝 RV32E、RVV 或混用软硬浮点），给出单精度（272 B）和纯整数（完整 144 B / 快速 80 B）的字节偏移 |
| [context.S](context.S) | 汇编切换核心：`_tx_thread_schedule`（首次调度）、`_tx_thread_system_return`（主动切换）、`wch_irq_entry`（异步中断公共入口）及 `.Lrestore` / `.Lrestore_call`（按目标帧的 `call_frame` 标记恢复现场并 `mret`） |
| [dispatch.c](dispatch.c) | C 语言调度胶水：用 `_Static_assert` 锁定 `wch_frame` 偏移，实现 `_tx_initialize_low_level`（4 KiB 中断栈 `irq_stack`、1 KiB 空闲栈 `idle_stack`、`idle()` 和时基初始化）、`_tx_thread_stack_build`（构造线程首帧）、`wch_dispatch` 和 `wch_irq_dispatch`（维护 `_tx_thread_system_state`、检查系统栈哨兵 `0xA5A5A5A5`、按需切换线程） |
| [wch_irq.h](wch_irq.h) | 提供 `WCH_THREADX_IRQ` 汇编宏，在大写 `.S` 文件里覆盖原厂弱中断向量，把外设中断接到普通 C 回调 |

## 修改端口时的注意事项

- 只有同步 U 态 ECALL 能按调用约定省去重复保存。`WCH_FAST_ECALL` 与 `WCH_FAST_SWITCH` 相互独立。手写 M 态函数需遵守当前 ABI，不能破坏 `s0..s11` 或单精度下的 `fs0..fs11`。异步中断和用户故障仍保存完整帧。修改这些路径后，先跑 ECALL 抢占回归，再上板检查等待中止和非法访问。
- 修改 `frame.h` 中的 `struct wch_frame` 或汇编偏移后，同步核对 `dispatch.c` 和 `user.c` 中的静态断言。
- 不要绕开 `WCH_THREADX_IRQ` 直接写带 `interrupt` 属性的 ISR。凡是调用 ThreadX 服务（或在混合态下可能打断 U 线程）的外设中断，都必须经 `wch_irq_entry` 和 `wch_irq_dispatch` 进入，退出时才能正确恢复或切换线程。
- 中断系统栈溢出会触发 `0xE1`。每次中断退出时 `wch_irq_dispatch` 都会检查 `irq_stack[0] == 0xA5A5A5A5u`，一旦改写立即停核。

栈帧字节布局、四条切换路径和双帧叠加预算见[移植详解](../../../docs/porting.md#五栈帧布局与上下文切换)。
