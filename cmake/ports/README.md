<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 处理器端口的构建入口。 -->

# 端口构建

[qingke.cmake](qingke.cmake) 是[青稞端口](../../ports/threadx/qingke/README.md)的构建入口。系列层先确定 `WCH_MARCH` 和 `WCH_MABI`，再调用 `wch_build_port()`。这个函数把编译、链接和头文件路径传给 `abi` 接口库，用公共的 `dispatch.c` 和所选子目录的 `context.S` 建立 `qingke` 对象库。

- `ilp32`、`ilp32f` 选 [i/](../../ports/threadx/qingke/i/README.md)。打开 `WCH_USER_MODE` 后再编入 `i/user.c`。
- `ilp32e` 选 [e/](../../ports/threadx/qingke/e/README.md)，必须打开 `WCH_COMPACT_TICK`。上游的 `tx_timer_interrupt.S` 使用 RV32E 没有的寄存器，不能加入 `WCH_KERNEL_EXTRA`。

两种配置在[板型清单](../../manifests/targets.json)里都写 `port = qingke`。是否默认开启 `WCH_INTEGER_ONLY` 由[单核](../single/target.cmake)和 [H4](../dual/target.cmake) 各自决定。新增型号先核对 ABI、栈帧和中断返回约定，避免同时引入两套 `frame.h`。
