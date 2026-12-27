<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief ThreadX 不同处理器端口的选择依据。 -->

# ThreadX 端口目录

青稞系列共用 [qingke/](qingke/README.md) 下的调度、中断绑定和节拍入口。每个镜像按 ABI 选一套上下文，首次调度、阻塞、唤醒和抢占都由同一份 [dispatch.c](qingke/dispatch.c) 处理。

- [qingke/i/](qingke/i/README.md) 管 32 个通用寄存器，支持整数和单精度浮点。CH32H417 的 V3F 和 V5F 分别链接一份 ThreadX。
- [qingke/e/](qingke/e/README.md) 给 V2A、V2C 使用，只有 x0～x15，按 ILP32E 约定保存寄存器。

新增型号时先复核 PFIC、异常返回、硬件压栈、FPU 和 ABI。各系列的组合见 [ThreadX 芯片对照表](../../docs/threadx.md#适配情况)，再按[新增目标](../../docs/add-target.md)接入构建与镜像校验。
