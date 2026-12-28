<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief 单核分场景极简示例说明、运行与验证方法。 -->

# 单核示例（`examples/single/`）

每个示例都有独立入口，不接串口和 LED 也能跑。前四个内核示例的 `example_count` 每 100 ms 加 1。FileX 示例显示重新挂载后读回的计数，NetX Duo 示例计 UDP 回显包数，NetX Crypto 示例计已完成的操作数，USBX 示例计回显字节数。

| `-DWCH_EXAMPLE=` | 源文件 | 行为 | 适用型号 |
| --- | --- | --- | --- |
| `basic`（纯 M 默认） | [basic.c](basic.c) | 单线程每 100 ms 休眠递增计数 | 全部 159 个单核（含 2 KiB RAM） |
| `timer` | [timer.c](timer.c) | 100 ms 周期软件定时器发信号量唤醒线程 | 全部 159 个单核（含 2 KiB RAM） |
| `queue` | [queue.c](queue.c) | 发送线程每 100 ms 入队，高优先级线程取出计数 | RAM > 2 KiB 的单核 |
| `user_mode`（M/U 默认） | [user_mode.c](user_mode.c) | U 态线程经 `wch_u_sleep` + `wch_u_queue_send` 发计数，M 态接收 | 支持 U 态的单核（`-DWCH_USER_MODE=ON`） |
| `filex` | [filex.c](filex.c) | [在 RAM 盘上写文件，重新挂载后读回](../../docs/filex.md) | 纯 M 态，至少 20 KiB RAM |
| `levelx` | [levelx.c](levelx.c) | [在片内或外部 Flash 上保存启动计数](#levelx-启动计数) | CH32V307RCT6 开发板（纯 M 态） |
| `netx` | [netx.c](netx.c)（复用 [netx_echo.h](../netx_echo.h)） | 片内 PHY 的 IPv4 Ping、UDP 和 TCP 回显 | CH32V307VCT6、CH32V317WCU6（纯 M 态） |
| `netx_crypto` | [netx_crypto.c](../netx_crypto.c) | SHA-256、HMAC-SHA-256 和 AES-128-GCM 加解密 | 纯 M 态，至少 16 KiB RAM 和 64 KiB Flash |
| `usbx` | [usbx/echo.c](../usbx/echo.c) | P4 高速 / P6 全速 / 双口 CDC ACM 与 WinUSB 回显 | CH32V317WCU6（纯 M 态） |

## 构建内核示例与看结果

按[根目录快速上手](../../README.md#先跑起来)准备环境后，以 `ch32v307vct6` 为例，改 `$chip` 就能换型号，切示例建议换构建目录：

```powershell
$chip = "ch32v307vct6"
$out = "build/examples/$chip-release"
python tools/fetch.py --target $chip
cmake --preset single-release -B $out -DWCH_TARGET=$chip
cmake --build $out
# 切示例追加 -DWCH_EXAMPLE=timer 或 queue；试 M/U 改用 single-user（V4B/V3B 无 PMP 加 -DWCH_PMP=OFF）
```

把 `$out/single.bin` 烧录到程序区起点（见[原厂工具烧录](../../tools/README.md#用原厂工具烧录)）。用调试器连上运行 1 秒再暂停：`wch_fault` 应为 0，`wch_timer_hz` 为核对后的系统时钟，`wch_ticks` 约增加 1000，前四个示例的 `example_count` 约增加 10。计数不动或停机先查 [ThreadX 排错表](../../docs/threadx.md#6-双核-h417-和排错速查)，换节拍定时器或查芯片时钟见 [docs/threadx.md](../../docs/threadx.md)。

## LevelX 启动计数

CH32V307RCT6 开发板可选片内 Flash 或板载 W25Q16。先核对[引脚表](../../boards/single/ch32v307/README.md#ch32v307rct6-开发板的-flash-接线)和[分区范围](../../docs/levelx.md#分区和容量)，保存原程序和数据。重新下载时只擦除程序占用的页，整片擦除会清掉片内卷。

两个预设各生成一份 `build/examples/<预设名>/single.bin`，一次烧录一份。默认用内部振荡器倍频至 96 MHz，配置时加 `-DWCH_STORAGE_MHZ=8` 可切到 8 MHz，改回时指定 `-DWCH_STORAGE_MHZ=96`。

```powershell
python tools/fetch.py --target ch32v307rct6 --levelx
cmake --preset single-levelx-v307-internal
cmake --build --preset single-levelx-v307-internal
cmake --preset single-levelx-v307-spi
cmake --build --preset single-levelx-v307-spi
```

两个卷各有一个 `COUNT.BIN`。空白卷首次启动后 `example_count` 为 1，复位后变成 2。每次启动只更新一次，卸载后重新挂载并读回成功，线程就结束。计数不符合预期时看 [LevelX 排错](../../docs/levelx.md#排错)。

## NetX Duo 直连回显

驱动设计、实测速率和移植步骤见 [docs/netxduo.md](../../docs/netxduo.md)。

用带 8 MHz 晶振的开发板，把片内 PHY 网口直连电脑有线网卡。网卡保持自动协商，无 DHCP 时 Windows 会自动分配 `169.254.x.x/16` 地址：

| 开发板 | 预设 | 固定 IP | 出厂 MAC 全 FF 时的备用地址 |
| --- | --- | --- | --- |
| [CH32V307VCT6](../../boards/single/ch32v307/README.md)（10M） | `single-netx` | `169.254.30.7/16` | `02:57:43:48:03:07` |
| [CH32V317WCU6](../../boards/single/ch32v317/README.md)（10/100M） | `single-netx-v317` | `169.254.31.7/16` | `02:57:43:48:03:17` |

```powershell
# CH32V317WCU6（V307 换成 ch32v307vct6 / single-netx / 169.254.30.7）
python tools/fetch.py --target ch32v317wcu6 --netx
$preset = 'single-netx-v317'; $board = '169.254.31.7'
cmake --preset $preset
cmake --build --preset $preset
```

烧录 `single.bin` 后，先 `ping -4 $board` 确认链路已通，再用下面的 PowerShell 代码测 UDP 5007 回显（TCP 5007 同理，单连接空闲 30 s 断开）：

```powershell
$udp = [System.Net.Sockets.UdpClient]::new()
try {
    $udp.Client.ReceiveTimeout = 2000
    $udp.Connect($board, 5007)
    $data = [Text.Encoding]::ASCII.GetBytes('NetX Duo')
    [void]$udp.Send($data, $data.Length)
    $peer = [Net.IPEndPoint]::new([Net.IPAddress]::Any, 0)
    [Text.Encoding]::ASCII.GetString($udp.Receive([ref]$peer))
} finally { $udp.Dispose() }
```

调试器里的 `example_count` 是 UDP 回显包数，`tcp_echo_bytes` 是 TCP 回显字节数。改 IP 或子网掩码直接修改 [netx.c](netx.c) 中的 `WCH_NETX_ADDRESS` 和 `WCH_NETX_MASK`。双核 H417 示例见[双核直连回显](../dual/README.md#netx-duo-直连回显)。

## 独立运行 NetX Crypto

无需连接网线。以 CH32V317WCU6 为例，在仓库根目录执行以下命令。

```powershell
python tools/fetch.py --target ch32v317wcu6 --netx
cmake --preset single-netx-crypto-v317
cmake --build --preset single-netx-crypto-v317
```

用[原厂工具](../../tools/README.md#用原厂工具烧录)烧录 `build/examples/single-netx-crypto-v317/single.bin` 并复位。工作线程执行一轮后退出，调试器中的 `example_count` 应停在 4，`wch_fault` 应为 0。查看 [`crypto_result` 各字段和示例密钥的使用限制](../README.md#独立运行-netx-crypto)。

## USBX 高速虚拟串口

驱动细节、实测速率和移植步骤见 [docs/usbx.md](../../docs/usbx.md)。双口同时接线前先确认[P4/P6 VBUS 供电隔离](../../boards/single/ch32v317/README.md#双口供电)。

```powershell
python tools/fetch.py --target ch32v317wcu6 --usbx
$preset = 'single-usbx-v317'   # 可选：single-usbx-v317 / -winusb / -fs / -fs-winusb / -dual
cmake --preset $preset
cmake --build --preset $preset
```

烧录 `single.bin`（双口同样只烧这一个镜像）后，按所选模式验证：

CDC ACM 模式下电脑会出现 USB 串行设备（VID `1A86` / PID `FE0C`），关闭串口工具本地回显发数据会原样返回，也可以直接用 PowerShell 核对：

```powershell
$dev = @(Get-PnpDevice -PresentOnly -Class Ports | Where-Object {
    $_.InstanceId -like 'USB\VID_1A86&PID_FE0C\*' -and $_.Status -eq 'OK'
})
if ($dev.Count -ne 1 -or $dev[0].FriendlyName -notmatch '\((COM\d+)\)') { throw '请确认只有一块 V317 跑 CDC 示例' }
$uart = [System.IO.Ports.SerialPort]::new($Matches[1], 115200)
$uart.ReadTimeout = 2000; $uart.WriteTimeout = 2000; $uart.DtrEnable = $true
try {
    $uart.Open(); $uart.WriteLine('V317 USBX')
    if ($uart.ReadLine() -ne 'V317 USBX') { throw '回显不一致' }
    'V317 USBX 回显通过'
} finally { $uart.Dispose() }
```

WinUSB 模式下 Windows 会自动绑定系统 WinUSB 驱动，不分配 COM 口，接口 GUID 为 `{F7ADB823-FFAC-4625-A5EA-28D0368F363A}`，`0x01` OUT 写入、`0x82` IN 读回。双口并发会同时枚举 P4 `V317 USBX Bulk`（序列号 `V317UX0101`）和 P6 串口（`V317FS0102`），`example_count` 计 P4 字节数，`usbfs_example_count` 计 P6 字节数。

收发流程见[回显示例](../usbx/README.md)。[config.h](../usbx/config.h) 按构建模式选择 DMA 缓冲大小。P4 单口优化 WinUSB 用 2×10 KiB，CDC 或未优化 WinUSB 用 2×9 KiB，开启 TraceX 用 3×3 KiB。P6 单口用 3×1 KiB。双口优化用 P4 2×6 KiB 和 P6 2×768 B，双口 Debug 用 P4 2×4608 B 和 P6 2×768 B，并将六个线程栈增至 1536 B。
