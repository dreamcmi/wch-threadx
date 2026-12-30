<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief H417 USBHS 七路 CDC ACM 接线、回显与端点分配。 -->

# 七路 CDC ACM 回显

CH32H417QEU6 的 P2 接一根 USB 数据线，电脑会枚举出 7 个虚拟串口。每个口单独控制 DTR。置位后，发给哪个口的数据就从哪个口原样返回。清零后，板子仍接收数据并丢弃，下次置位时不会补发。

## 编译和烧录

在仓库根目录执行。依赖已备好时可跳过第一条。

```powershell
python tools/fetch.py --target ch32h417qeu6 --usbx
cmake --preset dual-usbx-multi-cdc
cmake --build --preset dual-usbx-multi-cdc
```

1. 拔掉 P2，接好 P3 和 LinkE。P2 和调试口共用 PB8、PB9。
2. 用[原厂工具](../../../../tools/README.md#用原厂工具烧录)把 `build/examples/dual-usbx-multi-cdc/v5f_pair.bin` 写到偏移 0 并校验。它包含 V3F 引导和 V5F 应用。要单独运行 V3F，可改用同目录的 `v3f.bin`。
3. 停止调试，断开板端 P3。把 P2 接到电脑，按一次 RESET。固件先留出约 5 秒调试时间，再启动 USBHS。

## 在电脑上使用

Windows 会给各接口分配 COM 号。用下面的命令查看对应关系，按 `MI_xx` 找到表中的接口。COM 号不一定连续，也不一定按端口顺序分配。

```powershell
Get-PnpDevice -PresentOnly -Class Ports |
    Where-Object { $_.InstanceId -like 'USB\VID_1A86&PID_FE63&MI_*' } |
    Sort-Object InstanceId |
    Format-Table FriendlyName, InstanceId -AutoSize
```

打开两个串口助手窗口，分别选两个 COM 口。关闭本地回显、自动追加换行和硬件流控，波特率可选 115200。只在第一个窗口勾选 DTR，两个窗口都发十六进制 `00 41 0D FF`。第一个窗口应收到相同的 4 字节，第二个窗口应保持空白。交换两个窗口的 DTR 设置再发一次，回显也应随之交换。单独勾选 RTS 不会打开回显。

有些串口工具会在打开时自动置位 DTR。若关掉 DTR 后仍能看见刚输入的字，先检查本地回显和接收区里已经缓存的数据。板子无法撤回电脑已经收到的字节。

连续传大块数据时，让电脑同时读写，或分成小块发送并逐块读回。每路只有一块 512 字节缓冲，板子回完当前包才接收下一包。若电脑一直写到接收队列塞满才开始读，写操作可能超时。其余串口仍可以收发。

## 端点分配

| 端口 | Windows 接口 | 控制 / 数据接口 | 批量 OUT | 批量 IN | 通知 IN |
| --- | --- | --- | --- | --- | --- |
| 1 | `MI_00` | 0 / 1 | `0x01` | `0x81` | `0x89` |
| 2 | `MI_02` | 2 / 3 | `0x02` | `0x82` | `0x8A` |
| 3 | `MI_04` | 4 / 5 | `0x03` | `0x83` | `0x8B` |
| 4 | `MI_06` | 6 / 7 | `0x04` | `0x84` | `0x8C` |
| 5 | `MI_08` | 8 / 9 | `0x05` | `0x85` | `0x8D` |
| 6 | `MI_0A` | 10 / 11 | `0x06` | `0x86` | `0x8E` |
| 7 | `MI_0C` | 12 / 13 | `0x07` | `0x87` | `0x8F` |

EP0 处理枚举和 `SET_CONTROL_LINE_STATE`。每路占用一对独立的批量收发端点，EP1 到 EP7 全部用完。高速每包最多 512 字节，全速每包最多 64 字节。EP9 到 EP15 是通知地址，与对应的数据 IN [复用发送寄存器](../../../../ports/usbx/usbhs/README.md#h417-p2-突发传输)。本例保留通知端点，不主动发送 `SERIAL_STATE`。

## 代码入口

[example.c](example.c) 的 `example_init()` 创建 7 个工作线程。第一个线程在 `start_device()` 中注册 7 个 CDC ACM 实例。每个线程在 `echo_thread()` 中处理自己的端口，收发缓冲位于 USBHS 能访问的 SRAM。

`line_changed()` 只在 DTR 变化时撤销该口的在途请求并更新会话编号。线程读完后核对编号，避免把上一次打开时收到的包发给新会话。波特率和 RTS 的变化不会中断回显。

[USBX 构建配置](../../../../cmake/usbx.cmake) 单独为这个示例分配 7 个类实例、14 个接口和 21 个非零端点地址。配置描述符占 471 字节，控制缓冲设为 512 字节。
