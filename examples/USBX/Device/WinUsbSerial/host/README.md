<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief WinUsbSerial 调试助手、Python 接口和 Windows x64 DLL 的使用与构建。 -->

# WinUsbSerial Windows 调试助手

先按[板端说明](../README.md)烧录，断开 P3 后接 P2。在设备管理器中应能看到 `WCH WinUSB Serial`。使用系统 WinUSB 驱动，应用独占打开设备。使用 Python 或 C/C++ 前，先关闭调试助手中所有通道。

## 直接运行

构建好的 `WinUsbSerial.exe` 在 `build/examples/dual-usbx-winusb-serial/host/` 下。可以单独复制到另一台 Windows x64 电脑，无需单独安装 Python。程序只连接 `WCHSER0701`，核对接口和管道后才允许发送。

- 点「打开」只开当前通道，点「全部打开」开七路。界面默认勾选 DTR，打开后即回显。需要只收不回时，先取消勾选再打开。RTS 单独保存，不影响回显。
- 选择波特率和串口格式后立即应用。自定义波特率输入后按 Enter。勾选 DTR 或 RTS 不会提交尚未确认的输入。纯 USB 模式下这些参数只供设备读取。
- 输入文本后按 Ctrl+Enter 或点「发送」，使用 UTF-8，不追加换行。「HEX 发送」接受 `00 41 0D FF` 或 `00410DFF`。「HEX」切换收发记录的显示方式。
- 「定时发送」按当前通道的间隔重复，最短 50 ms。每路最多一笔发送任务。发送文件时按原始字节每次写 64 KiB，停止该路定时任务。发送期间关闭通道，助手等当前分块返回后释放该路，其他通道可继续收发。已经送到设备的字节无法撤回。
- 断线会停止发送，开启「重连」后自动尝试重新打开，不重发旧内容。波特率等参数有误时，先修正参数，再点「打开」。
- RX 和 TX 均按电脑方向显示。计数和每秒速率按上位机取到的数据更新。文件的 TX 计数在整次发送成功后更新。窗口保留最近 300 条收发记录，每条显示前 256 字节。文本预览若在多字节字符中间分段，可切到 HEX 查看原始数据。
- 「保存 RX / TX」把两个方向的原始字节分别写入所选文件和同目录的 `*-sent.bin`，每个方向只保留最近 1 MiB。「清空」清除界面记录和统计。要撤销在途数据，可关闭再打开该路，或在程序里调用 `purge()`。

## 从源码构建

用 Visual Studio 的 **x64 Native Tools Command Prompt** 切到仓库根目录。需要 MSVC、Windows SDK 和 64 位 Python 3.10 以上版本。用图形界面时 Python 应带 Tcl/Tk。

```bat
set "app=examples\USBX\Device\WinUsbSerial\host"
call "%app%\build_host.cmd"
python "%app%\assistant_gui.py"
```

需要打包时，在装有 PyInstaller 的环境中执行下面的命令。生成的 EXE 已包含 DLL。

```bat
call "%app%\build_host.cmd" exe
build\examples\dual-usbx-winusb-serial\host\WinUsbSerial.exe
```

[build_host.cmd](build_host.cmd) 先编译 [ws.cpp](ws.cpp)，引用与固件共用的 [ws_protocol.h](../ws_protocol.h)，输出 `WinUsbSerial.dll` 和 `WinUsbSerial.lib`。带 `exe` 参数时，再打包 [assistant_gui.py](assistant_gui.py)。[winusb_serial.py](winusb_serial.py) 先在脚本同目录查找 DLL，再找仓库的构建目录。

## Python 接口

在本目录新建 Python 文件并执行。示例同时打开两路，第 1 路回显，第 7 路先关闭 DTR，再切换为回显。

```python
from winusb_serial import Serial

with Serial(1, dtr=True) as a, Serial(7, timeout=0.1) as b:
    a.write(b"hello")
    b.write(b"discard")
    print(a.read(5), b.read(7))       # b'hello' b''
    b.dtr = True
    b.write(bytes.fromhex("00 41 0D FF"))
    print(b.read(4).hex(" "))         # 00 41 0d ff
    print(b.status())
```

每个 `Serial` 实例占用一个通道，同进程内共享设备。Python 默认 DTR、RTS 都为低。`read(n)` 等到收齐 n 字节或超时，超时时返回已读部分。`timeout` 以秒为单位，默认 1，0 立即返回，`None` 一直等。`in_waiting` 给出当前已缓存字节数。

打开时可用 `Serial(3, baudrate=230400, bits=7, parity=2, stop=0)` 设置 7E1。打开后用 `configure()` 修改。数据位为 5～8，校验 0～4 依次为无、奇、偶、标记、空格，停止位 0～2 依次为 1、1.5、2 位。通道号只读，换路时另开实例。

同一路建议由一个线程读取、一个线程写入。分别给 `dtr`、`rts` 赋值会保留另一条线的状态。要一次改两条线，用 `set_lines(dtr=True, rts=False)`。仅读写 RTS 不清缓存。DTR 跳变、`purge()` 或关闭会唤醒正在阻塞的 `read()` 并抛出 `OSError`，避免拼接两次会话的数据。

`write()` 传入字节数据。发送单字节 `0x03` 用 `write(b"\x03")`，直接传整数会报错。接收线程为每路预留最多 1 MiB 应用缓存，满后暂停取数。发送大文件时请同时读取，或逐块写入并读回。写入默认超时 5 秒，发生错误时可能已有一部分数据送达。应用应按自己的协议检查进度。`close()` 只关闭本路，最后一路关闭时释放 WinUSB 句柄。

## C / C++ 接口

包含 [ws.h](ws.h) 并链接 `WinUsbSerial.lib`，运行时将 DLL 放到调用程序同目录。所有接口按 Windows x64 ABI 导出，返回值 0 为成功，其余为 Win32 错误码。`ws_disconnect()` 无返回值。

1. `ws_connect(&device)` 打开一次，按需调用 `ws_open(device, channel, 1)`。
2. `ws_lines(device, channel, 1)` 置位 DTR。需要同时置位 RTS 时传 3。用 `ws_config()` 设置线路参数，`ws_query()` 回读。
3. 每路可同时运行一个 `ws_read()` 和一个 `ws_write()`。超时用毫秒。DLL 的读函数按可用长度返回，收齐定长数据需循环读取。读超时返回成功且实际长度为 0，底层读请求会保留到下次调用。
4. 改变控制线、清空或关闭某路前，先结束该路正在执行的 API 调用。用 `ws_purge()` 清空，或 `ws_open(device, channel, 0)` 关闭。所有调用结束后执行 `ws_disconnect(device)`。

`ws_query()` 可查询未打开的通道。通道号超出 1～7 时返回 `ERROR_INVALID_PARAMETER`（87）。对未打开的通道收发、设置参数或清空缓存会返回 `ERROR_NOT_READY`（21）。DTR 切换或清空失败时先重新打开该路，设备拔出后应释放旧句柄并重新连接。
