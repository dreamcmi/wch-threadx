<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief RV32I 的整数、单精度现场和可选的用户态入口。 -->

# RV32I 上下文

这里处理 x0～x31。端口直接根据编译器内置的 RISC-V 宏（`__riscv_flen` 与 `__riscv_float_abi_soft` / `__riscv_float_abi_single`）自动选择整数帧（`ilp32`）或单精度浮点帧（`ilp32f`），外部工程无需额外定义 `WCH_INTEGER_ONLY` 宏；带 FPU 的芯片整套按 `-march=rv32imac -mabi=ilp32` 编译即可走纯整数模式，应用、ThreadX、中断和库都要用同一套 ABI。

| 文件 | 用途 |
| --- | --- |
| [frame.h](frame.h) | C 和汇编共用的偏移表。整数完整帧 144 字节，主动切换的短帧 80 字节，单精度帧 272 字节 |
| [context.S](context.S) | 首次调度、主动切换、中断抢占和异常返回。按目标线程的 `call_frame` 恢复现场，再执行 `mret` |
| [wch_user.h](wch_user.h) | 用户线程配置、对象授权表和 `wch_u_*` 接口 |
| [user_irq.h](user_irq.h) | 混合态的 `wch_push_frame` 宏。在第一次写栈前用 `mscratch` 找回可信内核栈 |
| [user.c](user.c) | 系统调用的参数检查、授权、阻塞和用户故障处理。H417 的 PMP 硬件配置见 [user_memory.c](../../../../soc/ch32h4/user_memory.c) |

默认跑纯 M 态。启用 `WCH_USER_MODE` 才链接 `user.c`。`WCH_FAST_SWITCH` 控制主动切换，`WCH_FAST_ECALL` 控制同步系统调用。手写汇编必须遵守当前 ABI，保留 s0～s11 和硬浮点下的 fs0～fs11。异步中断和用户故障仍用完整帧。

改栈帧时一起核对 [公共调度](../dispatch.c) 和 `user.c` 的静态断言。各条路径的栈预算见 [ThreadX 内核文档](../../../../docs/threadx.md#适配效果)，用户线程的双栈、抢占和故障处理见 [M/U 与 PMP 指南](../../../../docs/user-mode.md)。
