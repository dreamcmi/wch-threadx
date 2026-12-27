<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 单核分场景极简示例说明与构建方法。 -->

# 单核示例（`examples/single/`）

每个示例有独立入口。前四个内核示例的 `example_count` 每 100 ms 加 1。[NetX Duo 示例](#netx-duo-直连回显)按 UDP 回显包数计数，[USBX 示例](#usbx-高速虚拟串口)按回显字节数计数。所有示例均可在没有调试串口和 LED 的情况下运行。

| `-DWCH_EXAMPLE=` | 源文件 | 说明 | 适用型号 |
| --- | --- | --- | --- |
| `basic`（纯 M 默认） | [basic.c](basic.c) | 1 个线程周期 `tx_thread_sleep(100)` 递增计数 | 全部 159 个单核型号（含 2 KiB RAM） |
| `timer` | [timer.c](timer.c) | 周期软件定时器（100 ms）释放信号量唤醒工作线程 | 全部 159 个单核型号（含 2 KiB RAM） |
| `queue` | [queue.c](queue.c) | 发送线程每 100 ms 入队，高优先级接收线程取出更新计数 | RAM > 2 KiB 的单核型号 |
| `user_mode`（M/U 默认） | [user_mode.c](user_mode.c) | U 态发送线程经 `wch_u_sleep` + `wch_u_queue_send` 上报，M 态线程接收 | 支持 U 态的单核型号（需 `-DWCH_USER_MODE=ON`） |
| `netx` | [netx.c](netx.c) | 内置 PHY、IPv4 Ping、UDP 和 TCP 回显 | CH32V307VCT6、CH32V317WCU6，纯 M 态 |
| `usbx` | [usbx.c](usbx.c) | USBHS 设备、CDC ACM 或 WinUSB 回显 | CH32V317WCU6，纯 M 态 |

`WCH_EXAMPLE` 默认为 `auto`：纯 M 构建自动选 `basic.c`，开启 `-DWCH_USER_MODE=ON`（或使用 `single-user` 预设）时自动选 `user_mode.c`。各内核对 M/U 与 PMP 的硬件支持见 [M/U 与 PMP 速查](../../docs/user-mode.md)。

## 构建与切换示例

先按[根目录说明](../../README.md#先跑起来)准备工具。以下命令以 `ch32v307vct6` 为例，修改 `$chip` 即可切到 `ch32v003f4p6`、`ch592f` 等[已登记型号](../../manifests/targets.json)；追加 `-DWCH_EXAMPLE=timer` 或 `-DWCH_EXAMPLE=queue` 即可切换示例：

```powershell
$chip = "ch32v307vct6"
$out = "build/examples/$chip-release"
python tools/fetch.py --target $chip
cmake --preset single-release -B $out -DWCH_TARGET=$chip
cmake --build $out
python tools/mrs.py $out --target $chip
```

切换其他示例建议改用独立构建目录，例如：

```powershell
cmake --preset single-release -B build/examples/$chip-queue -DWCH_TARGET=$chip -DWCH_EXAMPLE=queue
cmake --build build/examples/$chip-queue
```

体验 M/U 混合态（含硬件 PMP，V4B/V3B 无硬件 PMP 时追加 `-DWCH_PMP=OFF`）：

```powershell
cmake --preset single-user -B build/examples/$chip-user -DWCH_TARGET=$chip
cmake --build build/examples/$chip-user
```

目录内会生成 `single.elf`、`single.bin`、`device/` 和（运行 `mrs.py` 后的）`mrs3/`。只用 CMake 时可以跳过 `mrs.py`。

核对芯片型号和容量后，将对应构建目录的 `single.bin` 写到程序区偏移 `0`，回读比对一致后再复位运行。操作见[原厂工具烧录](../../tools/README.md#用原厂工具烧录)。

## 怎么看运行结果

使用调试器时只需接好对应板子的调试口、供电和地线，先确认丝印、工作电压和[时钟要求](../../docs/single.md)。

- `wch_fault` 正常为 0，`wch_timer_hz` 为启动时核对过的时钟频率。
- 放开运行 1 秒再暂停，`wch_ticks` 应约增加 1000，前四个示例的 `example_count` 应约增加 10（调试器暂停时间不计入）。
- 默认使用内核 SysTick 作为时基（`WCH_TIM=auto` / `systick`）；启用 SysTick 时禁止在内核启动后调用原厂 SDK 的 SysTick 延时函数（`Delay_Init` / `Delay_Us` / `Delay_Ms`，CH569 含 `mDelayuS` / `mDelaymS`），任务延时请用 `tx_thread_sleep()`，或传 `-DWCH_TIM=<硬件定时器编号>` 切回硬件 TIM/TMR。
- 计数停了，先查 [启动和节拍排错](../../docs/single.md#运行不起来时先看哪儿)。

## NetX Duo 直连回显

使用带 8 MHz 晶振的开发板，从**内置 PHY** 对应的 RJ45 口直连电脑有线网卡，网卡保持自动协商。用 WCH-Link 连接调试口。示例用于隔离直连链路，未配置网关或 DHCP。

| 开发板 | PHY | 构建预设 | 固定 IP | 出厂地址无效时的本地 MAC |
| --- | --- | --- | --- | --- |
| [CH32V307VCT6](../../boards/single/ch32v307/README.md) | 10M | `single-netx` | `169.254.30.7/16` | `02:57:43:48:03:07` |
| [CH32V317WCU6](../../boards/single/ch32v317/README.md) | 10/100M | `single-netx-v317` | `169.254.31.7/16` | `02:57:43:48:03:17` |

按板型选一组命令，在仓库根目录的同一个 PowerShell 窗口执行。

```powershell
# CH32V307VCT6
python tools/fetch.py --target ch32v307vct6 --netx
$preset = 'single-netx'
$board = '169.254.30.7'
```

```powershell
# CH32V317WCU6
python tools/fetch.py --target ch32v317wcu6 --netx
$preset = 'single-netx-v317'
$board = '169.254.31.7'
```

然后构建对应的固件。

```powershell
cmake --preset $preset
cmake --build --preset $preset
```

用[原厂工具](../../tools/README.md#用原厂工具烧录)把 `build/examples/<预设>/single.bin` 写入对应板的程序区起点并复位。需要 IDE 工程时执行 `python tools/mrs.py "build/examples/$preset"`。两种预设均采用 96 MHz HCLK，固定启用 `TX_NO_WFI`，让空闲时的 MAC DMA 继续工作。空闲功耗会增加。使用 SysTick 时，内核启动后禁止调用 SDK 的 SysTick 延时函数。

Windows 有线网卡未获取 DHCP 地址时，等待其自动分配另一个 `169.254.x.x/16` 地址。用 `ipconfig` 核对有线网卡后执行 `ping -4 $board`，用 `Get-NetAdapter` 核对协商速率。已有其他子网配置时，可在 [netx.c](netx.c) 中调整 `WCH_NETX_ADDRESS` 和 `WCH_NETX_MASK` 后重新构建。同时接入多块板前应分别设置不重复的 MAC 和 IP。

向开发板的 **UDP 5007** 或 **TCP 5007** 发送字节串，应原样收回。UDP 单报文载荷不超过 1472 字节。TCP 每次服务一个连接，空闲约 30 秒后关闭。下面的 PowerShell 命令可检查 UDP 回显。

```powershell
$udp = [System.Net.Sockets.UdpClient]::new()
try {
    $udp.Client.ReceiveTimeout = 2000
    $udp.Connect($board, 5007)
    $data = [Text.Encoding]::ASCII.GetBytes('NetX Duo')
    [void]$udp.Send($data, $data.Length)
    $peer = [Net.IPEndPoint]::new([Net.IPAddress]::Any, 0)
    [Text.Encoding]::ASCII.GetString($udp.Receive([ref]$peer))
} finally {
    $udp.Dispose()
}
```

上面的命令适合检查连通性。测 V317 百兆吞吐时，先确认网卡协商为 100 Mbps 全双工。TCP 在同一连接上并行发送和读取连续数据，UDP 用带序号的 1472 字节报文，保持多包在途。逐包等回显会把往返延迟计入每次发送。单向有效吞吐按核对成功的回显字节数乘 8 再除以用时计算，收发字节只计一次。

调试器中的 `example_count` 为成功提交的 UDP 回显包数，`tcp_echo_bytes` 为成功提交的 TCP 回显字节数。实际收发以电脑核对的数据为准。连续发送短段时请同时读取回显，包池紧张时 TCP 会通告零窗口，发送端可能暂停并重传。示例为直连保留 3 个 ARP 表项，接入多台设备时需重新核算容量。另见[驱动与包所有权](../../ports/netxduo/eth/README.md)和[构建及 TraceX 容量要求](../../cmake/single/README.md)。

## USBX 高速虚拟串口

[usbx.c](usbx.c) 在 CH32V317WCU6 的 P4（USBHS）和 P6（USBFS）提供独立的字节流回显。P4 使用支持高速的数据线，P6 使用全速数据线。连接双口前请先核对[评估板供电和 VBUS 隔离](../../boards/single/ch32v317/README.md#usbfs-全速设备)。WCH-Link 的调试串口与示例无关。

| 预设 | P4 | P6 |
| --- | --- | --- |
| `single-usbx-v317` | CDC ACM | 关闭 |
| `single-usbx-v317-winusb` | WinUSB | 关闭 |
| `single-usbx-v317-fs` | 关闭 | CDC ACM |
| `single-usbx-v317-fs-winusb` | 关闭 | WinUSB |
| `single-usbx-v317-dual` | WinUSB | CDC ACM |

### 构建和烧录

```powershell
python tools/fetch.py --target ch32v317wcu6 --usbx
$preset = 'single-usbx-v317-dual' # 单口改用表中对应预设
cmake --preset $preset
cmake --build --preset $preset
```

用[原厂工具](../../tools/README.md#用原厂工具烧录)将 `build/examples/$preset/single.bin` 写到用户 Flash 起始位置，复位运行。双口只烧录一个镜像。CMake 构建时[隔离两套 USBX](../../cmake/single/README.md#usbx-设备)，仅单口支持用 `python tools/mrs.py "build/examples/$preset" --target ch32v317wcu6` 导出 MRS3 工程。

双口应同时看到 P4 的 `V317 USBX Bulk`（序列号 `V317UX0101`）和 P6 的 USB 串行设备（序列号 `V317FS0102`）。两口可各自打开，同一端口发出的内容由原端口返回。切换预设前关闭电脑端程序。示例使用 EVT 演示标识 `1A86:FE0C`，单口 P4 CDC 保留原来的无序列号配置，P6 WinUSB 使用 `V317FS0103`。产品须使用获授权的 VID/PID 和唯一序列号。

### CDC ACM

Windows 会显示新的 USB 串行设备。找到对应的 COM 口，关闭终端本地回显，发送文本或任意二进制数据，板子按原顺序返回相同的字节。可在 Windows PowerShell 里直接核对一次。

```powershell
$devices = @(Get-PnpDevice -PresentOnly -Class Ports | Where-Object {
    $_.InstanceId -like 'USB\VID_1A86&PID_FE0C\*' -and $_.Status -eq 'OK'
})
if ($devices.Count -ne 1 -or $devices[0].FriendlyName -notmatch '\((COM\d+)\)') {
    throw '请确认只有一块 V317 运行 CDC 示例'
}
$uart = [System.IO.Ports.SerialPort]::new($Matches[1], 115200)
$uart.ReadTimeout = 2000
$uart.WriteTimeout = 2000
$uart.DtrEnable = $true
try {
    $uart.Open()
    $uart.WriteLine('V317 USBX')
    if ($uart.ReadLine() -ne 'V317 USBX') { throw '回显内容不一致' }
    'V317 USBX 回显通过'
} finally {
    $uart.Dispose()
}
```

虚拟波特率不限制 USB 速率。一次写入可能由多次读取返回。CDC 在整包结尾追加零长度包，避免主机等待后续数据。连续发送大块数据时要同时读取，避免回显占满缓冲。

### WinUSB 批量传输

P4 在 Windows 上显示为 `V317 USBX Bulk`，P6 单口 WinUSB 显示为 `V317 USBX FS Bulk`。USBX 自定义类按 [Microsoft OS 1.0 描述符说明](https://learn.microsoft.com/en-us/windows-hardware/drivers/usbcon/automatic-installation-of-winusb)提供 `WINUSB` 兼容 ID 和接口 GUID `{F7ADB823-FFAC-4625-A5EA-28D0368F363A}`。Windows 自动绑定系统 WinUSB 驱动。WinUSB 接口不分配 COM 口。

电脑端用该接口 GUID 枚举设备，调用 `WinUsb_Initialize` 后在接口 0 操作下列管道。

| 操作 | 管道 | 约定 |
| --- | --- | --- |
| `WinUsb_WritePipe` | 0x01 OUT | 发送原始数据，无协议头 |
| `WinUsb_ReadPipe` | 0x82 IN | 收到与发出等长、同序的字节流，按实际返回长度累计 |

主机应预先排入异步读取，再交叠写入。高速模式下可从每次 64 KiB、每个方向 8 笔在途请求开始。整包结尾不补零长度包，最后一笔读取长度不能超过剩余期望长度，短包返回后须继续读取未收齐的部分。

默认回显使用一对批量端点。应用改为单向连续写入时，可让主机每笔请求与设备接收块等长，再按实际负载调整队列深度。多路独立上行数据可参考 [USBHS 并行读取](../../ports/usbx/usbhs/README.md#并行读取)扩展接口。

### 调试与移植

收发线程交接同一块 DMA 缓冲。短包立即交付，读请求在两个节拍内未填满时交付已确认的数据。[示例源码](usbx.c)按运行模式分配缓冲，表中列出块数和每块容量。

| 模式 | P4 USBHS | P6 USBFS |
| --- | --- | --- |
| 单口 WinUSB，开启编译优化 | 2 × 10 KiB | 3 × 1 KiB |
| 单口 WinUSB，关闭编译优化，或单口 CDC ACM | 2 × 9 KiB | 3 × 1 KiB |
| 单口开启 TraceX，任一设备类 | 3 × 3 KiB | 3 × 1 KiB |
| 双口，开启编译优化 | 2 × 6 KiB | 2 × 768 B |
| 双口，关闭编译优化 | 2 × 4608 B | 2 × 768 B |

- 通过 USB 集线器连接信息检查实际速度。高速时批量端点最大包为 512 B，全速为 64 B。设备描述符中的 USB 版本号不能说明当前协商速率。
- P4 使用 10 KiB 块时，USBX 内存池为 2 KiB，接收栈为 1 KiB。双口关闭编译优化时（如默认 Debug），两口的控制、收发线程栈均增至 1536 B。
- `example_count` 累加成功回显的字节数。双口下它只计 P4，P6 单独使用 `usbfs_example_count`。实际数据以主机逐字节比对为准。
- 单口可用 `-DWCH_TRACE=ON -DWCH_TRACE_BYTES=4096 -DWCH_TRACE_OBJECTS=32` 开启 [TraceX](../../docs/tracex.md)。此时按表中 TraceX 行分配缓冲，P4 发送线程栈增至 1.5 KiB。双口暂不支持 TraceX，扩大线程栈或调整缓冲容量前要核对 SRAM 余量。
- 更换描述符或设备类时，按 [USBHS](../../ports/usbx/usbhs/README.md) 和 [USBFS](../../ports/usbx/usbfs/README.md) 的端点编号、DMA 对齐和缓冲区寿命要求调整配置。
