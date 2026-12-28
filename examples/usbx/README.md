<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX 设备回显的入口、数据流和改动位置。 -->

# USBX 设备回显

按 [H417 P1](../dual/README.md#usbx-全速设备)、[H417 P2](../dual/README.md#usbx-高速设备)或 [V317 P4 / P6](../single/README.md#usbx-高速虚拟串口) 选择预设、接线并发送一段数据。主机应收到相同字节，`example_count` 按成功写回的字节数递增。H417 P2 复用调试引脚，运行时断开 LinkE，在主机端检查回显。

H417 P2 启动时等待 5 秒，然后按 40 µs 的空闲间隔交付未收满的整包。若改为定长读取，见[高速端点传输约定](../../ports/usbx/usbhs/README.md#h417-p2-突发传输)。

## 从回显改成自己的业务

从 [echo.c](echo.c) 的 `receive_entry()` 开始读。它启动设备，然后在循环里取一个空闲块，调用 `receive_block()` 收到数据，最后通知发送线程。要处理收到的数据，可以在 `receive_block(&blocks[i])` 返回后、交给 `ready_blocks` 前修改 `blocks[i].data` 和 `blocks[i].length`。长度不得超过该块的容量。

`send_entry()` 按相同次序取块。只有连接仍有效时才写回，发送结束后把块还给 `free_blocks`。两个线程可同时操作不同块，同一块在传输结束前只归一个线程使用。USB 批量传输是字节流，应用消息可能跨块，也可能合在一块里。

| 要修改的内容 | 文件 |
| --- | --- |
| 收发线程、缓冲块交接和计数 | [echo.c](echo.c) |
| 块数、块长、USBX 内存池、线程栈、优先级和读超时 | [config.h](config.h) |
| 连接主机、启用和撤销配置、丢弃上次连接的数据 | [device.c](device.c) 和 [device.h](device.h) |
| 设备标识、接口、端点和字符串 | [descriptors.h](descriptors.h)，只由 `device.c` 引入 |
| 虚拟串口的类注册、激活和同步读写 | [cdc_acm.c](cdc_acm.c) |
| 自定义批量类、微软兼容 ID、接口 GUID 和请求处理 | [winusb.c](winusb.c) |

每个端口只编译 `echo.c`、`device.c` 和一个设备类文件。手工移植时让设备类和 [USBX 配置](../../ports/usbx/README.md)保持一致。H417 独占 TIM6，V317 双口由 CMake 分别编译高速 WinUSB 和全速 CDC ACM，再隔离全速实例的符号。整个镜像只保留一个 `tx_application_define()`，双口的第二个计数器为 `usbfs_example_count`。
