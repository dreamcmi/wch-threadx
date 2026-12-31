<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief WinUsbSerial 七路字节流、独立 DTR 回显和 Windows 调试助手。 -->

# WinUsbSerial 七路类串口

CH32H417QEU6 的 P2 接一根数据线，Windows 识别为一个 `WCH WinUSB Serial` 设备。打开[配套调试助手](host/README.md)就能在 CH1～CH7 之间切换。每路单独收发、单独配置 DTR。切到另一页时，已打开的通道继续接收。

默认使用 Windows 自带的 WinUSB 驱动，不分配 COM 号。要在普通串口助手里用这份固件，可在测试机上安装[七路虚拟串口驱动](driver/README.md)。安装后改由 COM 口收发，下面的 WinUSB 调试助手和 DLL 需要恢复系统驱动后才能使用。

希望使用 Windows 自带的串口驱动时，可换用[七路 CDC ACM](../../Composite/MultiCdc/README.md) 固件。只需要七对端点、主机预先知道回显长度时，可看[七路批量回显](../WinUsbMultiBulk/README.md)。

## 编译和烧录

在仓库根目录运行。已准备好依赖时跳过第一条。

```powershell
python tools/fetch.py --target ch32h417qeu6 --usbx
cmake --preset dual-usbx-winusb-serial
cmake --build --preset dual-usbx-winusb-serial
```

1. P2 和 P3 共用 PB8、PB9。先拔下 P2，保持 P1 空着，再将 P3 接到 LinkE。按一下 RESET。
2. 按[原厂工具烧录说明](../../../../tools/README.md#用原厂工具烧录)核对板型和写入范围，备份原固件和存储区。把 `build/examples/dual-usbx-winusb-serial/v5f_pair.bin` 写到偏移 0 并回读校验。它包含 V3F 引导和 V5F 应用。V3F 单核运行时用同目录的 `v3f.bin`。
3. 停止调试，断开板端 P3，接 P2 到电脑后按一次 RESET。固件留出约 5 秒的调试窗口，再启动 USBHS。重新烧录前先拔掉 P2。

## 试一下两个通道

打开 `build/examples/dual-usbx-winusb-serial/host/WinUsbSerial.exe`。第一次使用需[单独构建 Windows 程序](host/README.md)，CMake 固件预设只生成板上镜像。

1. 点「全部打开」，选 CH1，勾选「DTR 回显」。选「HEX 发送」，输入 `00 41 0D FF`，点击「发送」。勾选「HEX」后，RX 与 TX 都应显示这 4 个字节。
2. 切到 CH2，取消「DTR 回显」，发送相同内容。此时只有 TX。CH1 的 DTR 和接收计数保持原样。
3. 重新勾选 CH2 的 DTR，再发送 `55 AA`。CH2 只回显本次的两个字节。RTS 不改变回显开关。

关闭 DTR 后，固件仍接收并丢弃本路数据。DTR 改变、关闭通道或执行清空请求时，本路旧会话失效，USB 请求被撤销，待发送的旧块不会转到新会话。已交付应用的字节和界面历史仍保留。USB 设备复位后所有通道关闭。主机重新打开时可恢复各自的参数。

## 自己接应用

[winusb_serial.h](winusb_serial.h) 声明板端接口。[example.c](example.c) 包含设备描述符、EP0 请求、USBX 类入口和收发线程。应用只需替换 `reader()`、`writer()` 的数据处理部分。每路只允许一个 OUT 读者和一个 IN 写者。阻塞调用放在线程里，沿用示例的控制线程抢占阈值。

板端、Windows DLL 和虚拟串口驱动共用 [ws_protocol.h](ws_protocol.h)，其中定义了通道数、包长、控制线、请求码和协议版本。改动状态字段时，需同时核对 `control_request()`、[ws_status](host/ws.h)、[Python 解包格式](host/winusb_serial.py) 中的 `_STATUS` 与 `_FIELDS`，以及 [BusPrepare()](driver/bus.c)。布局不兼容时递增 `WS_VERSION` 并重新构建固件、DLL 和驱动。

| 接口 | 作用 |
| --- | --- |
| `winusb_serial_wait(port, &session)` | 等主机打开 1～7 路中的指定通道，取得当前会话 |
| `winusb_serial_dtr(session)` | 查询本路 DTR。会话已失效时也返回 0 |
| `winusb_serial_read(session, data, capacity, &actual)` | 收到数据后按实际长度交付。缓冲至少 512 B |
| `winusb_serial_write(session, data, length)` | 向指定通道发送，可由设备主动调用。主机需持续读。当前示例只在 DTR 为高时回显 |

数据缓冲按 4 字节对齐，V5F 需要放在 USBHS 可访问的 `.usb_dma` 段。调用返回前不复用缓冲。发生会话切换时丢弃返回的过期数据，再调用 `winusb_serial_wait()`。发送操作可能阻塞，保持各路线程独立。

## 端点和字节流

| 通道 | CH1 | CH2 | CH3 | CH4 | CH5 | CH6 | CH7 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 电脑写入 OUT | `01` | `02` | `03` | `04` | `05` | `06` | `07` |
| 电脑读取 IN | `81` | `82` | `83` | `84` | `85` | `86` | `87` |

地址为十六进制。只使用接口 0，所有数据都是原始字节，不加通道号、换行或长度头。一次写入可能分成多次读取，两次写入也可能合在一起。应用协议自行约定长度或分隔符。

每路两个线程交替使用两块 DMA 缓冲。主机停读时，该路两块都被占用后暂停接收，其他通道仍可工作。普通收发时，IN 末包是整包就补零长度包，主机可按实际长度结束本次读取。零长度包不计入数据。高速最大包长 512 B，全速 64 B。

| 配置 | 默认值和影响 |
| --- | --- |
| `RX_GAP_US` | 40 µs，仅 EP1 OUT 高速变长读使用。值越小越早交付连续整包。其他通道按包接收 |
| `FAST_BLOCK` | CH1、CH2 各两块 60 KiB，EP1 OUT 和 EP2 IN 支持突发 DMA |
| `BLOCK` | CH3～CH7 各两块 8 KiB。普通接收一次一个最大包，定长模式可使用整块 |
| `pool` | USBX 协议栈内存池 16 KiB。修改块长时保留 512 B 对齐，并核对生成的 `v5f.map` 和 `v3f.map` |

[构建配置](../../../../cmake/usbx.cmake) 启用同号双向端点，分配 14 个非零端点地址。未使用额外的中断端点。所有管道共享 P2 的总线带宽。

## EP0 协议

示例设备标识为 `1A86:FE65`，序列号为 `WCHSER0701`。Microsoft OS 1.0 描述符沿用 [ux_winusb_ms.h](../../common/ux_winusb_ms.h) 的接口 GUID 和请求码 `0x20`。下面的请求发给接口 0，写为 `0x41`，读为 `0xC1`。保持 `wIndex=0`，`wValue` 高字节为通道号 1～7，低字节为参数。未注明的参数和数据长度均为 0。

| bRequest | 用途 | 参数或数据 |
| --- | --- | --- |
| `0x31` | 打开并重置本路 | 默认 115200、8N1、DTR 和 RTS 均低，清零收发计数 |
| `0x32` | 设置控制线 | 参数 bit 0 为 DTR，bit 1 为 RTS。例如 CH3 仅置 DTR 时 `wValue=0x0301` |
| `0x33` | 设置线路参数 | 7 字节，依次为小端波特率 u32、停止位、校验、数据位。编码同 CDC ACM，参数只保存，不限速 |
| `0x34` | 读取状态 | 24 字节，布局见 [ws_status](host/ws.h)。设备 RX 计电脑写入，TX 计电脑读回。32 位计数自然回绕 |
| `0x35` | 清空本路 | 保留控制线和线路参数，回到字节流模式 |
| `0x36` | 切换本路定长测速 | 需 DTR 高，参数 1 开启、0 恢复。使用本路同号 OUT 和 IN |
| `0x37` | 关闭本路 | 撤销本路请求并清除控制线 |

只有显式开启定长模式后才解析 [USB1 帧](../../Performance/ThroughputBench/README.md#计时和帧格式)。该模式用已知长度传输，不补零长度包。先结束该路普通收发，再切换模式。退出时关闭通道或清空本路。原测速程序按专用序列号找设备，不能直接打开本例。
