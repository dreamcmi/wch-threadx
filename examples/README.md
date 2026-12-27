<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 按芯片核数与场景拆分的极简可运行示例目录。 -->

# 示例目录（`examples/`）

每个示例可以独立构建和运行。通过 `-DWCH_EXAMPLE=<名称>` 切换示例，默认值为 `auto`。

- [single/](single/README.md) 包括 `basic`（单线程休眠）、`timer`（定时器 + 信号量）、`queue`（双线程消息队列）、`user_mode`（M/U 混合态）、[`filex`（RAM 盘读写）](../docs/filex.md)、[`netx`（V307 和 V317 直连回显）](single/README.md#netx-duo-直连回显)和 [`usbx`（CH32V317WCU6 单口或双口 CDC ACM 与 WinUSB 回显）](single/README.md#usbx-高速虚拟串口)。
- [dual/](dual/README.md)：双核示例，拆分为 `basic`（单线程）、`timer`（定时器 + 信号量）、`queue`（双线程消息队列）、`amp`（双核 AMP 握手）、`user_mode`（M/U 混合态）以及 [`netx`（CH32H417QEU6 直连回显）](dual/README.md#netx-duo-直连回显)。混合态的 AMP 镜像自动选用 `user_amp.c`。单双核的 NetX Duo 示例共用 [netx_echo.h](netx_echo.h)。

## 共用的错误检查

所有示例都包含 [example.h](example.h)。`tx_application_define()` 先调用 `example_init()`，在创建应用对象前用 `tx_thread_stack_error_notify()` 注册本核的线程栈错误通知。复制示例时请保留这个头文件及其相对路径。

- M 态调用预期成功的 API 时用 `example_check()` 核对结果。注册通知或其他调用失败会以 `0x20` 停机，`wch_fault_detail` 保存原始返回值。允许超时的调用先单独处理预期的超时状态。
- ThreadX 发现线程栈异常时，回调以 `0xE6` 停机，`wch_fault_detail` 保存出错的 `TX_THREAD` 地址。中断栈哨兵损坏由端口单独报告 `0xE1`。混合态下 ThreadX 检查的是线程的内核栈，U 栈异常另查 [wch_user_fault](../docs/user-mode.md#出错先查哪里)。
- U 态示例检查 `wch_u_sleep()` 和 `wch_u_queue_send()` 的返回值。调用失败时计数线程直接返回，由 ThreadX 线程外壳完成退出。
