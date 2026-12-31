<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX 等时双向回显的固件、端口选择与 Windows 收发方法。 -->

# USBX 等时回显

[example.c](example.c) 从 `0x02` 收一包，再从 `0x81` 原样发回。两个方向各有一个线程和一块 DMA 缓冲，最大包长都是 64 字节。全速每帧传一包，高速每 8 个微帧传一包，间隔都是 1 ms。

[echo.py](echo.py) 用 Windows 自带的 WinUSB 同时读写两个等时端点。它会逐包检查序号、内容和完成状态。这个示例用于检查双向数据和丢包情况，测批量吞吐请用 [ThroughputBench](../../Performance/ThroughputBench/README.md)。

## 选择设备口并构建

在仓库根目录运行。下面用 V307RCT6 的全速口举例，DM 接 PA11，DP 接 PA12，外部晶振为 8 MHz。换高速口时把 `FS` 改成 `HS`，接 PB6、PB7，另建构建目录。

```powershell
$part = "ch32v307rct6"
$port = "FS"
$out = "build/examples/iso-$part-$port"
python tools/fetch.py --target $part --usbx
cmake --preset single-usbx-v317 -B $out -DWCH_TARGET=$part -DWCH_USBX_PORT=$port -DWCH_EXAMPLE=USBX/Device/IsoLoopback
cmake --build $out
```

单核目标烧录 `$out/single.bin`。V307 和 V317 共用同一套 USB 构建选项，实际的目标由 `WCH_TARGET` 决定。其他系列的端口和时钟见[等时传输](../../../../ports/usbx/README.md#等时传输)。需要 MRS3 工程时执行 `python tools/mrs.py $out`。

遇到两路相同速率的设备口，先选 `FS` 或 `HS`，再按[第二路接线表](../../../../docs/usbx.md#等时传输)加对应的开关。比如 V203C8T6 选 `FS` 默认接 PB6、PB7。接 PA11、PA12 时，在同一条配置命令末尾加 `-DWCH_USBX_USBD=ON`，为它另建目录。独立 USBD 与 CAN 共用 512 B 分组存储器，不能同时使用。

H417 评估板的 P1、P2 使用不同镜像。下面选 P2，使用 V5F 运行设备栈。

```powershell
python tools/fetch.py --target ch32h417qeu6 --usbx
$out = "build/examples/iso-h417-hs"
cmake --preset dual-usbx-hs -B $out -DWCH_EXAMPLE=USBX/Device/IsoLoopback
cmake --build $out
```

先拔掉 P2，通过 P3 从偏移 0 烧录并回读校验带 V3F 引导的 `$out/v5f_pair.bin`。停止调试、断开 P3，再接 P2 并按一次 RESET。固件会等约 5 秒再切换引脚。用 P1 时改用 `dual-usbx-fs` 和新目录，烧录 `v3f.bin`，P2 留空。

## Windows 上收发

多轮测试和结果汇总见 [USBX 等时测试工程](../../../../tests/usbx/README.md)，测试名为 `loopback`。单独运行 `echo.py` 时可以加 `--json` 输出机器可读的统计。

1. 使用 Windows 8.1 或更新版本和 Python 3.8 或更新版本。首次枚举完成后，设备管理器中应出现 `WCH USBX ISO Loopback`。固件提供 Microsoft OS 1.0 描述符，使用系统的 WinUSB 驱动。没有 COM 口。
2. 一次只连接一块运行此固件的板。脚本查找 `1A86:FE32`、序列号 `WCHISO001` 和独立接口 GUID，找不到或匹配到多个接口时停止。
3. 执行下面的命令。脚本选择接口 0 的 Alt 1，先预约 96 帧读取，再从第 17 帧开始发送 64 包，每包 64 字节。结束后切回 Alt 0。

```powershell
python examples/USBX/Device/IsoLoopback/echo.py
```

正常时有效回显为 64，缺包、错误、重复、乱序均为 0，脚本退出码为 0。前后预留的读帧会收到空包，空包不算有效回显。若主机始终只能读到空包，先确认接口已切到 Alt 1，再看调试器里的 `stream.received` 是否增长。Windows 等时接口的约束见 [WinUSB 等时传输](https://learn.microsoft.com/windows-hardware/drivers/usbcon/getting-set-up-to-use-windows-devices-usb)。

WinUSB 可能把这 96 帧拆成多段读取。每段的第一个包从 `Offset = 0` 重新计数，接收缓冲区仍按每帧 64 字节连续排列。脚本在段首更新基址，再核对包偏移和内容。直接把每个 `Offset` 当作整块缓冲区的下标，会把前段数据重复读出来。

## 回显速率和往返时间

按每 1 ms 传满 64 B 计算，OUT 和 IN 各为 **0.512 Mbps**。回显的两个方向传送同一份数据，计算有效吞吐时只计一份。高速配置的 `bInterval = 4` 对应 8 个微帧，仍为 1 ms，所以接到高速口后单向数据率不变。

每轮发送 64 包，共 4,096 B。脚本还要预约读写、接收预留的空包并切换接口，整轮耗时包含这些步骤。`echo.py` 只核对回显完整性，没有逐包测量往返延迟。1 ms 是端点服务间隔，不能用作往返时间上限。满带宽估算见[等时传输的周期和带宽](../../README.md#等时传输的周期和带宽)。

## 改包长和收发周期

- `PACKET_SIZE` 同时决定收发描述符和缓冲区大小。OUT 必须按最大包长提交，短包和零长包按实际长度回传。USBFS 的 EP1、EP2 最多 64 字节。调整高速包长前应把高速和全速描述符分开，并同步修改上位机的 `SIZE` 和每帧读写长度。
- `ISO_CONFIG(1u)` 用于全速，`ISO_CONFIG(4u)` 用于高速。改变 `bInterval` 后，主机的包数、缓冲长度和预约帧数也要按新的服务间隔换算。
- `PACKET_COUNT` 是接收与发送之间排队的包数，默认 4。主机只写不读时，队列满了会丢弃最旧的一包，并增加 `stream.dropped`。队列空时 IN 回零长包。等时事务没有重传，扩大队列不能找回已经错过的总线周期。
- 主机切回 Alt 0 时，USBX 撤销两个端点的挂起请求，示例清空队列。再次切到 Alt 1 后从新收到的包开始回显。
