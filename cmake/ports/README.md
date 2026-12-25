<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 处理器端口的构建入口。 -->

# 端口构建

[qingke.cmake](qingke.cmake) 对应 [32 寄存器青稞端口](../../ports/threadx/qingke/README.md)。它定义 `wch_build_port()`，创建 `abi` 接口库和 `qingke` 对象库，同时给出要加入 ThreadX 的上游汇编清单 `WCH_KERNEL_EXTRA`。整数和浮点配置在这里统一选择。

新增 ABI 时先确认栈帧和中断返回约定。需要另一套端口时，在这里使用和 `ports/threadx/` 下同名的文件，按[板型清单](../../manifests/targets.json)的 `port` 选取。
